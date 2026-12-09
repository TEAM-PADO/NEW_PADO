#include "PADO/Character/PDHealthComponent.h"

#include "AbilitySystemComponent.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/PlayerState.h"
#include "GameplayEffect.h"
#include "Net/UnrealNetwork.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Rules/PDCampRules.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDPlayerController.h"
#include "PADO/AbilitySystem/Ability/PDGA_Revive.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "GameFramework/GameStateBase.h"
#include "TPSCharacterBase.h"
#include "PADO/Character/Struct/PDLifeStateChangedMessage.h"
#include "PADO/Character/Tag/PDCharacterGameplayTags.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "Settings/PDGameUserSettings.h"
#include "UI/PDUISubsystem.h"
#include "Tutorial/PDTutorialSubsystem.h"
#include "TimerManager.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"

namespace PDHealth
{
	/** 엔진 기본 충돌 프로필 중 래그돌용이다. */
	const FName RagdollCollisionProfile(TEXT("Ragdoll"));

	/** 래그돌을 시작하고 이만큼 지나면 몸을 재운다. 쓰러지고 구르는 데 충분한 시간이다. */
	constexpr float RagdollSleepDelay = 5.0f;

	/** 캠프 회복을 나눠 올리는 간격이다. 체력 표시가 끊겨 보이지 않을 만큼 잘다. */
	constexpr float CampRecoveryInterval = 0.1f;

	/** 맞았을 때 화면을 덮는 색, 시작 진하기, 사라지기까지의 시간이다. 시험값이다. */
	const FLinearColor DamageFlashColor(1.0f, 0.0f, 0.0f);
	constexpr float DamageFlashStartAlpha = 0.3f;
	constexpr float DamageFlashSeconds = 0.35f;

	FVector GetDamageDirection(const AActor& Victim, const FPDDamageEvent& Event)
	{
		const auto FromLocation = [&Victim](const FVector& Origin)
		{
			return Origin.ContainsNaN() ? FVector::ZeroVector : (Origin - Victim.GetActorLocation()).GetSafeNormal2D();
		};
		const auto FromActor = [&Victim, &FromLocation](const AActor* Source)
		{
			if (const auto* State = Cast<APlayerState>(Source)) Source = State->GetPawn();
			else if (const auto* Controller = Cast<AController>(Source)) Source = Controller->GetPawn();
			return IsValid(Source) && Source != &Victim ? FromLocation(Source->GetActorLocation()) : FVector::ZeroVector;
		};

		// 폭발은 피해를 적용하는 투사체가 곧 폭발 중심이다.
		if (Event.IsExplosion()) return FromActor(Event.EffectCauser);

		const FHitResult* Hit = Event.EffectSpec.GetEffectContext().GetHitResult();
		if (Hit && Hit->bBlockingHit && !Hit->TraceStart.Equals(Hit->TraceEnd))
		{
			const FVector Direction = FromLocation(Hit->TraceStart);
			if (!Direction.IsNearlyZero()) return Direction;
		}
		const FVector AttackerDirection = FromActor(Event.Instigator);
		return AttackerDirection.IsNearlyZero() ? FromActor(Event.EffectCauser) : AttackerDirection;
	}

	/** 나를 맞힌 AI의 몸이다. 플레이어 상태·컨트롤러는 조종 중인 몸으로, 투사체는 쏜 몸으로 바꾼다. 플레이어가 조종하는 몸은 표시하지 않는다. */
	APawn* GetAttackerPawn(const AActor& Victim, const FPDDamageEvent& Event)
	{
		const auto ToPawn = [](AActor* Source) -> APawn*
		{
			if (const auto* State = Cast<APlayerState>(Source)) return State->GetPawn();
			if (const auto* Controller = Cast<AController>(Source)) return Controller->GetPawn();
			if (auto* Pawn = Cast<APawn>(Source)) return Pawn;
			return Source ? Source->GetInstigator() : nullptr;
		};
		APawn* Attacker = ToPawn(Event.Instigator);
		if (!Attacker) Attacker = ToPawn(Event.EffectCauser);
		return IsValid(Attacker) && Attacker != &Victim && !Attacker->IsPlayerControlled() ? Attacker : nullptr;
	}
}

UPDHealthComponent::UPDHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UPDHealthComponent::InitializeWithAbilitySystem(UAbilitySystemComponent* InAbilitySystem)
{
	if (AbilitySystem.Get() == InAbilitySystem)
	{
		return;
	}

	UninitializeFromAbilitySystem();
	if (!InAbilitySystem)
	{
		return;
	}

	AbilitySystem = InAbilitySystem;

	// 체력이 없는 ASC면 이 몸은 다치지 않는다. 체력을 쓰지 않는 캐릭터다.
	if (const UPDHealthAttributeSet* Set = InAbilitySystem->GetSet<UPDHealthAttributeSet>())
	{
		HealthSet = Set;
		DamagedHandle = Set->OnDamaged.AddUObject(this, &UPDHealthComponent::HandleDamaged);
	}

	// 클라이언트에서는 생명 상태가 ASC보다 먼저 도착할 수 있다.
	ApplyStateTags();
    if (GetOwner()->HasAuthority() && !ReviveAbilityHandle.IsValid())
    {
        ReviveAbilityHandle = InAbilitySystem->GiveAbility(
            FGameplayAbilitySpec(UPDGA_Revive::StaticClass(), 1));
    }
}

void UPDHealthComponent::UninitializeFromAbilitySystem()
{
    if (IsValid(LifeState.Reviver))
    {
        LifeState.Reviver->GetHealthComponent()->CancelRevive();
    }
    CancelRevive();
    if (UAbilitySystemComponent* ASC = AbilitySystem.Get(); ASC && ReviveAbilityHandle.IsValid())
    {
        if (GetOwner()->HasAuthority()) ASC->ClearAbility(ReviveAbilityHandle);
    }
    ReviveAbilityHandle = FGameplayAbilitySpecHandle();

	if (const UPDHealthAttributeSet* Set = HealthSet.Get())
	{
		Set->OnDamaged.Remove(DamagedHandle);
	}

	DamagedHandle.Reset();
	HealthSet.Reset();
	RemoveStateTags();
	AbilitySystem.Reset();
}

bool UPDHealthComponent::Revive()
{
	const AActor* Owner = GetOwner();
	UAbilitySystemComponent* CurrentAbilitySystem = AbilitySystem.Get();
	const UPDHealthAttributeSet* Set = HealthSet.Get();
	if (!Owner || !Owner->HasAuthority() || LifeState.State != EPDLifeState::Downed ||
		!CurrentAbilitySystem || !Set)
	{
		return false;
	}

	CurrentAbilitySystem->SetNumericAttributeBase(
		UPDHealthAttributeSet::GetHealthAttribute(),
		FMath::Min(Set->GetMaxHealth(), ReviveHealth));
	SetLifeState(EPDLifeState::Alive, nullptr, nullptr);
	return true;
}

bool UPDHealthComponent::Kill(AActor* Instigator, AActor* EffectCauser)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || LifeState.State == EPDLifeState::Dead)
	{
		return false;
	}

	// 체력 표시가 살아 있는 값으로 남지 않게 한다. 피해 경로를 거치지 않으므로 다시 불리지 않는다.
	if (UAbilitySystemComponent* CurrentAbilitySystem = AbilitySystem.Get();
		CurrentAbilitySystem && HealthSet.IsValid())
	{
		CurrentAbilitySystem->SetNumericAttributeBase(
			UPDHealthAttributeSet::GetHealthAttribute(),
			0.0f);
	}

	SetLifeState(EPDLifeState::Dead, Instigator, EffectCauser);
	return true;
}

void UPDHealthComponent::BeginPlay()
{
    Super::BeginPlay();
    ConfigureHitBody();
}

void UPDHealthComponent::ConfigureHitBody()
{
    const APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
    USkeletalMeshComponent* DriverMesh = Character ? Character->GetMesh() : nullptr;
    USkeletalMeshComponent* Body = GetRagdollMesh();
    if (!DriverMesh || !Body || Body == DriverMesh || !Body->GetPhysicsAsset())
    {
        return;
    }

    // 숨긴 애니메이션 원본은 보이는 몸과 체형이 달라 보이는 머리의 22~30%를 놓쳤다(10-20 실측).
    // 총알만 보이는 몸의 물리 에셋으로 옮기고 다른 채널의 반응은 그대로 둔다.
    // 시체가 되면 TryStartRagdoll이 두 메시의 충돌을 다시 정한다.
    DriverMesh->SetCollisionResponseToChannel(PDCollisionChannel::Weapon, ECR_Ignore);
    Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    // 조준 판정은 탄을 막은 컴포넌트의 오브젝트 타입(Pawn)으로 대상인지 가린다. 몸이 원본의 역할을
    // 넘겨받으므로 같은 타입이어야 한다. 다르면 총알이 몸에서 벽처럼 멈추고 피해가 들어가지 않는다.
    Body->SetCollisionObjectType(DriverMesh->GetCollisionObjectType());
    Body->SetCollisionResponseToAllChannels(ECR_Ignore);
    Body->SetCollisionResponseToChannel(PDCollisionChannel::Weapon, ECR_Block);

    // AI 사격은 서버가 판정한다. 호스트 화면에 없는 몸도 자세와 물리 바디를 갱신해야
    // 맞는 자리가 실제 자세와 같다. 클라이언트는 보이는 대상만 쏘므로 기존 설정을 둔다.
    if (GetOwner()->HasAuthority())
    {
        Body->VisibilityBasedAnimTickOption =
            EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    }
}

void UPDHealthComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    bEndingPlay = true;
    if (IsValid(LifeState.Reviver))
    {
        LifeState.Reviver->GetHealthComponent()->CancelRevive();
    }

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DownedTimerHandle);
		World->GetTimerManager().ClearTimer(CampRecoveryTimerHandle);
		World->GetTimerManager().ClearTimer(DeathAnimationTimerHandle);
	}

	// ASC는 몸보다 오래 살 수 있다. 이 몸이 붙인 상태 태그를 떼야 다음 몸이 살아 있는 상태로 시작한다.
	UninitializeFromAbilitySystem();

	Super::EndPlay(EndPlayReason);
}

void UPDHealthComponent::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UPDHealthComponent, LifeState);
    DOREPLIFETIME(UPDHealthComponent, ReviveTarget);
}

void UPDHealthComponent::OnRep_LifeState(const FPDLifeStateStruct& PreviousLifeState)
{
	ApplyLifeState();
}

void UPDHealthComponent::HandleDamaged(const FPDDamageEvent& Event)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}

	if (LifeState.State == EPDLifeState::Alive && Event.NewHealth <= 0.0f)
	{
		// 튜토리얼은 혼자 하는 맵이라 살려 줄 동료가 없다. 기절 없이 바로 쓰러지고 처음부터 다시 한다.
		const bool bDown = bCanBeDowned && !UPDTutorialSubsystem::IsTutorialWorld(Owner);
		SetLifeState(
			bDown ? EPDLifeState::Downed : EPDLifeState::Dead,
			Event.Instigator,
			Event.EffectCauser);
	}
	else if (LifeState.State == EPDLifeState::Downed)
	{
        LifeState.DownedHealth = FMath::Max(0.0f, GetDownedHealth() - Event.Damage);
        LifeState.DownedHealthServerTime = GetServerTime();
        Owner->ForceNetUpdate();
        if (LifeState.DownedHealth <= 0.0f)
        {
            SetLifeState(EPDLifeState::Dead, Event.Instigator, Event.EffectCauser);
        }
        else if (!LifeState.Reviver)
        {
            StartDownedDrain();
        }
	}

	if (LifeState.State == EPDLifeState::Alive && PDCampRules::IsInCamp(Owner))
	{
		RestartCampRecovery();
	}

	// 같은 프레임에 먼저 들어온 약한 피해(도트 틱 등)가 뒤따른 공격의 흔들림을 지우지 않게 한다.
	const float ShakeScale = Event.GetHitShakeScale();
	const bool bNewFrame = LastDamageNoticeFrame != GFrameCounter;
	const bool bPlayCameraFeedback = bNewFrame || ShakeScale > LastNoticeShakeScale;
	if (bNewFrame)
	{
		LastDamageNoticeFrame = GFrameCounter;
		LastNoticeDirectionMask = 0;
		LastNoticeAttacker.Reset();
	}
	if (bPlayCameraFeedback)
	{
		LastNoticeShakeScale = ShakeScale;
	}

	FVector Direction = FVector::ZeroVector;
	bool bNewDirection = false;
	APawn* Attacker = nullptr;
	bool bNewAttacker = false;
	const APawn* Pawn = Cast<APawn>(Owner);
	if (LifeState.State == EPDLifeState::Alive && Pawn && Cast<APlayerController>(Pawn->GetController()))
	{
		// 같은 프레임에 같은 공격자에게 여러 번 맞으면 표식은 한 번만 갱신한다.
		Attacker = PDHealth::GetAttackerPawn(*Owner, Event);
		bNewAttacker = Attacker && LastNoticeAttacker.Get() != Attacker;
		if (bNewAttacker) LastNoticeAttacker = Attacker;
		Direction = PDHealth::GetDamageDirection(*Owner, Event);
		if (!Direction.IsNearlyZero())
		{
			// 같은 쪽에서 한 프레임에 들어온 산탄은 묶고, 여러 방향에서 맞으면 각각 알린다.
			const int32 Sector = FMath::RoundToInt(FMath::Atan2(Direction.Y, Direction.X) * (4.0 / UE_PI));
			const uint8 Mask = 1u << ((Sector + 4) % 8);
			bNewDirection = (LastNoticeDirectionMask & Mask) == 0;
			LastNoticeDirectionMask |= Mask;
		}
	}
	if (bPlayCameraFeedback || bNewDirection || bNewAttacker)
	{
		ClientNotifyDamageTaken(ShakeScale, Direction, bPlayCameraFeedback, Attacker);
	}
}

void UPDHealthComponent::ClientNotifyDamageTaken_Implementation(
	float ShakeScale, FVector_NetQuantizeNormal WorldDirection, bool bPlayCameraFeedback, APawn* Attacker)
{
	// 화면은 이 몸을 조종하는 로컬 플레이어에게만 있다. 서버에서 실행되는 AI 몸은 여기서 끝난다.
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!Controller || !Controller->IsLocalController() || !Controller->PlayerCameraManager)
	{
		return;
	}

	bool bDirectionShown = false;
	const ULocalPlayer* Player = Controller->GetPawn() == Pawn ? Controller->GetLocalPlayer() : nullptr;
	if (UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr)
	{
		if (!WorldDirection.IsNearlyZero())
		{
			bDirectionShown = UI->NotifyDamageDirection(FVector2D(WorldDirection.X, WorldDirection.Y));
		}
		if (Attacker)
		{
			UI->NotifyAttacker(Attacker);
		}
	}
	APlayerCameraManager* Camera = Controller->PlayerCameraManager;
	if (bDirectionShown && Camera->bEnableFading && Camera->FadeColor == PDHealth::DamageFlashColor &&
		Camera->FadeAlpha == FVector2D(PDHealth::DamageFlashStartAlpha, 0.0f))
	{
		// 같은 프레임에 방향 없는 피해가 먼저 도착했을 때 시작된 피격 플래시를 정리한다.
		Camera->StopCameraFade();
	}
	if (!bPlayCameraFeedback) return;
	if (!bDirectionShown)
	{
		Camera->StartCameraFade(PDHealth::DamageFlashStartAlpha, 0.0f, PDHealth::DamageFlashSeconds, PDHealth::DamageFlashColor);
	}

	if (ShakeScale > 0.0f && DamageCameraShake)
	{
		const UPDGameUserSettings* Settings = UPDGameUserSettings::Get();
		Camera->StartCameraShake(
			DamageCameraShake,
			ShakeScale * (Settings ? Settings->GetCameraShakeScale() : 1.0f));
	}
}

void UPDHealthComponent::RestartCampRecovery()
{
	// 맞는 동안에는 차지 않는다. 마지막 피격부터 다시 센다.
	GetWorld()->GetTimerManager().SetTimer(
		CampRecoveryTimerHandle,
		this,
		&UPDHealthComponent::TickCampRecovery,
		PDHealth::CampRecoveryInterval,
		true,
		CampRecoveryDelay);
}

void UPDHealthComponent::TickCampRecovery()
{
	UAbilitySystemComponent* CurrentAbilitySystem = AbilitySystem.Get();
	const UPDHealthAttributeSet* Set = HealthSet.Get();
	if (!CurrentAbilitySystem || !Set || LifeState.State != EPDLifeState::Alive ||
		!PDCampRules::IsInCamp(GetOwner()) || Set->GetHealth() >= Set->GetMaxHealth())
	{
		GetWorld()->GetTimerManager().ClearTimer(CampRecoveryTimerHandle);
		return;
	}

	CurrentAbilitySystem->SetNumericAttributeBase(
		UPDHealthAttributeSet::GetHealthAttribute(),
		FMath::Min(
			Set->GetMaxHealth(),
			Set->GetHealth() + Set->GetMaxHealth() * CampRecoveryMaxHealthPerSecond * PDHealth::CampRecoveryInterval));
}

void UPDHealthComponent::HandleDownedExpired()
{
	if (LifeState.State == EPDLifeState::Downed)
	{
		// 빈사로 만든 주체가 사망의 주체다.
		SetLifeState(EPDLifeState::Dead, LifeState.Instigator, LifeState.EffectCauser);
	}
}

void UPDHealthComponent::SetLifeState(
	EPDLifeState NewState,
	AActor* Instigator,
	AActor* EffectCauser)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || LifeState.State == NewState ||
		LifeState.State == EPDLifeState::Dead)
	{
		return;
	}

	LifeState.State = NewState;
	LifeState.Instigator = Instigator;
	LifeState.EffectCauser = EffectCauser;

	// 쓰러뜨린 공격이 넉백을 걸었으면 그 속도를 함께 보낸다. 넉백은 서버 이동에 다음
	// 틱에 반영되고 사망은 이동을 끄므로, 기록하지 않으면 어느 머신의 래그돌도 받지 못한다.
	const ACharacter* Character = Cast<ACharacter>(Owner);
	const UCharacterMovementComponent* Movement =
		Character ? Character->GetCharacterMovement() : nullptr;
	LifeState.ImpactVelocity = Movement ? Movement->PendingLaunchVelocity : FVector::ZeroVector;
	Owner->ForceNetUpdate();

    GetWorld()->GetTimerManager().ClearTimer(DownedTimerHandle);
    if (NewState == EPDLifeState::Downed)
    {
        LifeState.DownedHealth = MaxDownedHealth;
        LifeState.DownedHealthServerTime = GetServerTime();
        StartDownedDrain();
    }
    else
    {
        APDCharacterBase* PreviousReviver = LifeState.Reviver;
        LifeState.Reviver = nullptr;
        LifeState.DownedHealth = 0.0f;
        if (NewState == EPDLifeState::Dead && IsValid(PreviousReviver))
        {
            PreviousReviver->GetHealthComponent()->CancelRevive();
        }
    }

	ApplyLifeState();
}

void UPDHealthComponent::ApplyLifeState()
{
	const EPDLifeState PreviousState = AppliedState;
	if (PreviousState == LifeState.State)
	{
		return;
	}

	AppliedState = LifeState.State;
	ApplyStateTags();

	APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	if (Character && PreviousState == EPDLifeState::Alive)
	{
		// 손으로 하던 일은 서버와 조종하는 머신이 각자 끊는다.
		if (Character->HasAuthority() || Character->IsLocallyControlled())
		{
			CancelRevive();
			Character->InterruptHandActions();
		}

		// 꺼내기 모션은 연출이라 보는 머신마다 멈춘다.
		if (UPDHeldItemComponent* Hand = Character->GetHeldItemComponent())
		{
			Hand->StopDrawPresentation();
		}
	}

    if (Character && LifeState.State == EPDLifeState::Downed)
    {
        Character->ConsumeMovementInputVector();
        Character->StopJumping();
        if (ATPSCharacterBase* Player = Cast<ATPSCharacterBase>(Character))
        {
            Player->SetAimState(EPDAimState::Idle);
            Player->SetSprintIntent(false);
            Player->SetWalkIntent(false);
        }
        if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
        {
            if (Movement->MovementMode != MOVE_None)
            {
                MovementModeBeforeDowned = Movement->MovementMode;
                CustomMovementModeBeforeDowned = Movement->CustomMovementMode;
            }
            Movement->StopMovementImmediately();
            Movement->ClearAccumulatedForces();
            Movement->DisableMovement();
        }
    }
    else if (Character && PreviousState == EPDLifeState::Downed && IsAlive())
    {
        if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
        {
            Movement->SetMovementMode(static_cast<EMovementMode>(MovementModeBeforeDowned),
                CustomMovementModeBeforeDowned);
        }
    }
    if (Character && !IsAlive())
    {
        if (APDPlayerController* Controller = Cast<APDPlayerController>(Character->GetController()))
        {
            Controller->CloseInventoryForIncapacitation();
        }
    }

	if (Character && LifeState.State == EPDLifeState::Dead)
	{
		// 소지품은 서버가 정리한다. 시체에 남기고, 그 밖에 손에 든 것은 떨어뜨린다.
		if (Character->HasAuthority())
		{
			Character->ReleaseBelongingsOnDeath();
		}

		if (Character->ShouldSkipDeathPresentation())
		{
			FreezeForSkippedDeathPresentation();
		}
		else if (!TryPlayDeathAnimation())
		{
			TryStartRagdoll();
		}

		// 튜토리얼에서 플레이어가 쓰러지면 잠시 뒤 로딩창과 함께 튜토리얼을 처음부터 다시 연다.
		if (Character->HasAuthority() && Character->IsPlayerControlled() && UPDTutorialSubsystem::IsTutorialWorld(Character))
		{
			UPDTutorialSubsystem::RestartTutorialAfterDeath(Character);
		}
	}

	BroadcastLifeStateChanged(PreviousState);
}

void UPDHealthComponent::ApplyStateTags()
{
	FGameplayTagContainer DesiredTags;
	if (LifeState.State == EPDLifeState::Downed)
	{
		DesiredTags.AddTag(TAG_PD_State_Downed);
		DesiredTags.AddTag(TAG_PD_State_HandsBlocked);
	}
	else if (LifeState.State == EPDLifeState::Dead)
	{
		DesiredTags.AddTag(TAG_PD_State_Dead);
		DesiredTags.AddTag(TAG_PD_State_HandsBlocked);
	}

	UAbilitySystemComponent* CurrentAbilitySystem = AbilitySystem.Get();
	if (TaggedAbilitySystem.Get() == CurrentAbilitySystem && AppliedStateTags == DesiredTags)
	{
		return;
	}

	RemoveStateTags();
	if (!CurrentAbilitySystem || DesiredTags.IsEmpty())
	{
		return;
	}

	CurrentAbilitySystem->AddLooseGameplayTags(DesiredTags);
	TaggedAbilitySystem = CurrentAbilitySystem;
	AppliedStateTags = DesiredTags;
}

void UPDHealthComponent::RemoveStateTags()
{
	if (UAbilitySystemComponent* CurrentAbilitySystem = TaggedAbilitySystem.Get())
	{
		CurrentAbilitySystem->RemoveLooseGameplayTags(AppliedStateTags);
	}

	TaggedAbilitySystem.Reset();
	AppliedStateTags.Reset();
}

USkeletalMeshComponent* UPDHealthComponent::GetRagdollMesh() const
{
	const APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	if (!Character)
	{
		return nullptr;
	}

	if (RagdollMeshComponent.ComponentProperty.IsNone() &&
		RagdollMeshComponent.PathToComponent.IsEmpty())
	{
		return Character->GetMesh();
	}

	USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(
		RagdollMeshComponent.GetComponent(GetOwner()));
	return IsValid(Mesh) && Mesh->GetOwner() == Character ? Mesh : nullptr;
}

void UPDHealthComponent::FreezeForSkippedDeathPresentation()
{
	APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	if (!Character)
	{
		return;
	}
	// 사망 모션·래그돌 대신 그 자리에서 멈춘다. 다른 연출(엔딩 영상)이 화면을 덮을 때까지 몸이 넘어지지 않는다.
	if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
		Movement->ClearAccumulatedForces();
		Movement->DisableMovement();
	}
	if (UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	TArray<USkeletalMeshComponent*> Meshes;
	Character->GetComponents<USkeletalMeshComponent>(Meshes);
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		if (!Mesh) continue;
		if (UAnimInstance* Anim = Mesh->GetAnimInstance())
		{
			Anim->Montage_Pause(nullptr);
		}
		Mesh->bPauseAnims = true;
	}
}

bool UPDHealthComponent::TryPlayDeathAnimation()
{
	APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	USkeletalMeshComponent* Driver = Character ? Character->GetMesh() : nullptr;
	const USkeletalMesh* Asset = Driver ? Driver->GetSkeletalMeshAsset() : nullptr;
	const float Duration = IsValid(DeathAnimation) ? DeathAnimation->GetPlayLength() : 0.0f;
	if (!Asset || !IsValid(DeathAnimation) || IsNetMode(NM_DedicatedServer) ||
		!DeathAnimation->GetSkeleton() || DeathAnimation->GetSkeleton() != Asset->GetSkeleton() ||
		DeathAnimation->GetAdditiveAnimType() != AAT_None || !FMath::IsFinite(Duration) || Duration <= 0.0f)
		return false;

	// 사망 판정과 행동 중단은 즉시 처리하고, 물리 전환만 모션이 끝날 때까지 미룬다.
	if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
		Movement->ClearAccumulatedForces();
		Movement->DisableMovement();
	}
	Character->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Driver->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Driver->PlayAnimation(DeathAnimation, false);
	Driver->SetPlayRate(1.0f);
	GetWorld()->GetTimerManager().SetTimer(DeathAnimationTimerHandle,
		this, &ThisClass::TryStartRagdoll, Duration, false);
	return true;
}

void UPDHealthComponent::TryStartRagdoll()
{
	APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	if (bRagdollStarted || !Character || LifeState.State != EPDLifeState::Dead)
	{
		return;
	}

	bRagdollStarted = true;

	// 쓰러지기 직전의 속도를 래그돌이 이어받는다. 쓰러뜨린 넉백이 있으면 그 속도이고,
	// 없으면 이동 속도다.
	FVector InheritedVelocity = LifeState.ImpactVelocity;
	if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
	{
		if (InheritedVelocity.IsZero())
		{
			InheritedVelocity = Movement->Velocity;
		}
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
		Movement->SetComponentTickEnabled(false);
	}

	if (UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	// 래그돌은 연출이라 머신마다 따로 계산한다. 화면이 없는 데디케이티드 서버는 하지 않는다.
	USkeletalMeshComponent* Mesh = GetRagdollMesh();
	if (!Mesh || IsNetMode(NM_DedicatedServer) || !Mesh->GetPhysicsAsset())
	{
		OnRagdollStarted.Broadcast();
		return;
	}

	// 평가 중인 최종 포즈를 마친 뒤 그대로 물리에 넘긴다. AnimClass를 지우거나
	// 바꾸면 레퍼런스 포즈로 초기화되므로, 갱신만 멈추고 본/물리 틱은 유지한다.
	Mesh->HandleExistingParallelEvaluationTask(true, true);
	Mesh->bPauseAnims = true;
	Mesh->SetDisablePostProcessBlueprint(true);
	Mesh->VisibilityBasedAnimTickOption =
		EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	if (USkeletalMeshComponent* DriverMesh = Character->GetMesh();
		DriverMesh && DriverMesh != Mesh)
	{
		DriverMesh->SetSimulatePhysics(false);
		DriverMesh->SetAllBodiesSimulatePhysics(false);
		DriverMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		DriverMesh->bPauseAnims = true;
	}

	// 물리로 움직이는 몸이 캡슐이나 숨긴 애니메이션 원본을 따라가지 않게 한다.
	Mesh->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);

	// 얼굴 등 Copy Pose를 쓰는 자식은 몸의 물리 블렌딩이 끝난 뒤 포즈를 읽는다.
	TArray<USceneComponent*> Children;
	Mesh->GetChildrenComponents(true, Children);
	for (USceneComponent* Child : Children)
	{
		if (USkeletalMeshComponent* ChildMesh = Cast<USkeletalMeshComponent>(Child))
		{
			ChildMesh->SetTickGroup(TG_PostPhysics);
			ChildMesh->AddTickPrerequisiteComponent(Mesh);
		}
	}

	Mesh->SetCollisionProfileName(PDHealth::RagdollCollisionProfile);
	Mesh->SetAllBodiesSimulatePhysics(true);
	Mesh->SetSimulatePhysics(true);
	Mesh->WakeAllRigidBodies();
	Mesh->bBlendPhysics = true;
	Mesh->SetAllPhysicsLinearVelocity(InheritedVelocity);

	// 물리 에셋의 관절 위치 모터가 켜져 있으면 몸이 힘을 빼지 못하고 쓰러진 순간의 자세로
	// 버티며 떤다. 시체는 힘을 빼고, 속도 모터는 관절 감쇠로 남긴다.
	Mesh->SetAllMotorsAngularPositionDrive(false, false);

	// 손발이 제자리에서 떨며 엔진 수면 기준을 넘지 못해 계속 깨어 있는 경우가 있다.
	// 쓰러질 시간이 지나면 몸을 재운다.
	FTimerHandle SleepTimerHandle;
	GetWorld()->GetTimerManager().SetTimer(
		SleepTimerHandle,
		FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (USkeletalMeshComponent* RagdollMesh = GetRagdollMesh();
				RagdollMesh && RagdollMesh->IsSimulatingPhysics())
			{
				RagdollMesh->PutAllRigidBodiesToSleep();
			}
		}),
		PDHealth::RagdollSleepDelay,
		false);
	OnRagdollStarted.Broadcast();
}

void UPDHealthComponent::BroadcastLifeStateChanged(EPDLifeState PreviousState)
{
	OnLifeStateChanged.Broadcast(PreviousState, LifeState.State);

	// 메시지 라우터는 GameInstance 서브시스템이라 GameInstance가 없는 World에서는 없다.
	if (!UGameplayMessageSubsystem::HasInstance(this))
	{
		return;
	}

	FPDLifeStateChangedMessage Message;
	Message.Character = Cast<APDCharacterBase>(GetOwner());
	Message.PreviousState = PreviousState;
	Message.NewState = LifeState.State;
	Message.Instigator = LifeState.Instigator;
	Message.EffectCauser = LifeState.EffectCauser;
	UGameplayMessageSubsystem::Get(this).BroadcastMessage(
		TAG_PD_Message_Character_LifeStateChanged,
		Message);
}

float UPDHealthComponent::GetServerTime() const
{
    const UWorld* World = GetWorld();
    if (!World) return 0.0f;
    const AGameStateBase* State = World->GetGameState();
    return State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

float UPDHealthComponent::GetDownedHealth() const
{
    if (!IsDowned()) return 0.0f;
    if (LifeState.Reviver) return LifeState.DownedHealth;
    if (GetOwner()->HasAuthority())
    {
        const float Remaining = GetWorld()->GetTimerManager().GetTimerRemaining(DownedTimerHandle);
        return Remaining >= 0.0f
            ? FMath::Max(0.0f, Remaining * DownedHealthDrainPerSecond)
            : LifeState.DownedHealth;
    }
    return FMath::Max(0.0f, LifeState.DownedHealth -
        FMath::Max(0.0f, GetServerTime() - LifeState.DownedHealthServerTime) * DownedHealthDrainPerSecond);
}

bool UPDHealthComponent::GetReviveProgress(float& OutRemaining, float& OutDuration) const
{
    OutRemaining = 0.0f;
    OutDuration = 0.0f;
    if (!IsBeingRevived()) return false;
    // 실제 소생 Ability는 소생하는 사람의 ReviveDuration으로 끝난다. 그 몸을 못 읽으면 내 값을 쓴다.
    const UPDHealthComponent* SourceHealth = LifeState.Reviver->GetHealthComponent();
    OutDuration = SourceHealth ? SourceHealth->ReviveDuration : ReviveDuration;
    OutRemaining = FMath::Clamp(OutDuration - (GetServerTime() - LifeState.ReviveStartServerTime), 0.0f, OutDuration);
    return true;
}

void UPDHealthComponent::StartDownedDrain()
{
    if (!IsDowned() || LifeState.Reviver || bEndingPlay) return;
    LifeState.DownedHealthServerTime = GetServerTime();
    GetWorld()->GetTimerManager().SetTimer(DownedTimerHandle, this,
        &UPDHealthComponent::HandleDownedExpired,
        LifeState.DownedHealth / FMath::Max(0.01f, DownedHealthDrainPerSecond), false);
    GetOwner()->ForceNetUpdate();
}

bool UPDHealthComponent::CanReviveTarget(const APDCharacterBase* Target) const
{
    const APDCharacterBase* Source = Cast<APDCharacterBase>(GetOwner());
    const UPDHealthComponent* TargetHealth = Target ? Target->GetHealthComponent() : nullptr;
    if (!Source || !IsAlive() || !IsValid(Target) || Target == Source ||
        !Source->GetPlayerState() || !Target->GetPlayerState() ||
        !TargetHealth || !TargetHealth->IsDowned() || TargetHealth->GetDownedHealth() <= 0.0f ||
        FVector::DistSquared(Source->GetActorLocation(), Target->GetActorLocation()) >
            FMath::Square(ReviveReach))
    {
        return false;
    }
    FCollisionQueryParams Params(SCENE_QUERY_STAT(PDReviveSight), false, Source);
    Params.AddIgnoredActor(Target);
    return !GetWorld()->LineTraceTestByChannel(Source->GetPawnViewLocation(),
        Target->GetPawnViewLocation(), ECC_Visibility, Params);
}

bool UPDHealthComponent::TryStartRevive(APDCharacterBase* Target)
{
    UPDAbilitySystemComponent* ASC = Cast<UPDAbilitySystemComponent>(AbilitySystem.Get());
    if (!GetOwner()->HasAuthority() || !ASC || !ReviveAbilityHandle.IsValid() ||
        ASC->IsTimedActionActive() || IsReviving() || !CanReviveTarget(Target) ||
        Target->GetHealthComponent()->IsBeingRevived())
    {
        return false;
    }
    PendingReviveTarget = Target;
    const bool bStarted = ASC->TryActivateAbility(ReviveAbilityHandle);
    PendingReviveTarget.Reset();
    return bStarted && IsReviving();
}

void UPDHealthComponent::CancelRevive()
{
    if (UAbilitySystemComponent* ASC = AbilitySystem.Get();
        ASC && GetOwner()->HasAuthority() && ReviveAbilityHandle.IsValid())
    {
        ASC->CancelAbilityHandle(ReviveAbilityHandle);
    }
}

bool UPDHealthComponent::BeginBeingRevived(APDCharacterBase* Source)
{
    if (!GetOwner()->HasAuthority() || !IsDowned() || LifeState.Reviver ||
        !IsValid(Source) || GetDownedHealth() <= 0.0f) return false;
    LifeState.DownedHealth = GetDownedHealth();
    GetWorld()->GetTimerManager().ClearTimer(DownedTimerHandle);
    LifeState.Reviver = Source;
    LifeState.ReviveStartServerTime = GetServerTime();
    GetOwner()->ForceNetUpdate();
    return true;
}

void UPDHealthComponent::EndBeingRevived(APDCharacterBase* Source)
{
    if (LifeState.Reviver != Source) return;
    LifeState.Reviver = nullptr;
    LifeState.ReviveStartServerTime = 0.0f;
    StartDownedDrain();
    GetOwner()->ForceNetUpdate();
}

bool UPDHealthComponent::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
    const UPDHealthComponent* SourceHealth = Context.Instigator
        ? Context.Instigator->GetHealthComponent() : nullptr;
    const UPDAbilitySystemComponent* SourceASC = Context.Instigator
        ? Context.Instigator->GetPDAbilitySystemComponent() : nullptr;
    return SourceHealth && SourceASC && !SourceASC->IsTimedActionActive() &&
        !IsBeingRevived() && SourceHealth->CanReviveTarget(Cast<APDCharacterBase>(GetOwner()));
}

bool UPDHealthComponent::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
    return Context.Instigator && Context.Instigator->GetHealthComponent()->TryStartRevive(
        Cast<APDCharacterBase>(GetOwner()));
}
