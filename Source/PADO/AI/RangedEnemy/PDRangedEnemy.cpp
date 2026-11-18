#include "PDRangedEnemy.h"
#include "PDAIRangedAttackAbility.h"
#include "PDRangedEnemyController.h"
#include "Equipment/PDAIEquipmentComponent.h"
#include "PADO/AI/Components/PDAIWeaponControlComponent.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "Abilities/GameplayAbility.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Net/UnrealNetwork.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "UObject/ConstructorHelpers.h"

APDRangedEnemy::APDRangedEnemy(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bReplicates = true;
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->GetNavAgentPropertiesRef().bCanCrouch = true;
	// 경로 이동도 출발부터 최고 속도로 뛰지 않고 가속한다. 500cm/s까지 약 0.63초.
	// 최고 속도는 기존 순찰/엄폐 상태가 정하고, 아래 기본값은 BP의 CharacterMovement에서 조정한다.
	Movement->GetNavMovementProperties()->bUseAccelerationForPaths = true;
	Movement->bRequestedMoveUseAcceleration = true;
	Movement->MaxAcceleration = 800.0f;
	// 마찰에 의한 급정지 대신 일정한 감속을 사용한다. 500cm/s에서 약 0.42초.
	Movement->BrakingDecelerationWalking = 1200.0f;
	Movement->bUseSeparateBrakingFriction = true;
	Movement->BrakingFriction = 0.0f;
	AttackAbilityClass = UPDAIRangedAttackAbility::StaticClass();
	AIEquipment = CreateDefaultSubobject<UPDAIEquipmentComponent>(TEXT("AIEquipment"));
	AIWeaponControl = CreateDefaultSubobject<UPDAIWeaponControlComponent>(TEXT("AIWeaponControl"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> DeathMotion(
		TEXT("/Game/PADO/AI/Animations/Death/UEFN_Death_Front_01.UEFN_Death_Front_01"));
	GetHealthComponent()->SetDeathAnimation(DeathMotion.Object);
}

void APDRangedEnemy::GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	Super::GetActorEyesViewPoint(OutLocation, OutRotation);
	if (!bCombatAiming)
	{
		// 순찰과 수색 시 몸 방향에 ABP와 같은 살피기 오프셋을 더한다.
		OutRotation = GetActorRotation();
		if (bInvestigationScanActive) OutRotation.Yaw += InvestigationScanYaw;
	}
}

void APDRangedEnemy::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDRangedEnemy, InvestigationScanYaw);
	DOREPLIFETIME(APDRangedEnemy, HitReaction);
}

float APDRangedEnemy::GetHitFeedbackServerTime() const
{
	const UWorld* World = GetWorld();
	if (!World) return 0.0f;
	const AGameStateBase* State = World->GetGameState();
	return State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

float APDRangedEnemy::GetHitAimPunchSpreadDegrees() const
{
	if (bDeathProcessed || !IsAlive() || HitAimPunchStartServerTime < 0.0f || HitAimPunchRecoverySeconds <= 0.0f)
		return 0.0f;
	const float Age = GetHitFeedbackServerTime() - HitAimPunchStartServerTime;
	const float Strength = FMath::Clamp(1.0f - Age / HitAimPunchRecoverySeconds, 0.0f, 1.0f);
	return FMath::Clamp(HitAimPunchSpreadDegrees, 0.0f, 30.0f) * Strength;
}

FPDRangedHitReactionPlayback APDRangedEnemy::GetHitReactionPlayback() const
{
	FPDRangedHitReactionPlayback Playback;
	if (bDeathProcessed || !IsAlive() || !IsValid(HitReaction.Animation) ||
		HitReaction.StartServerTime < 0.0f || HitReaction.Duration <= 0.0f)
		return Playback;
	// 만료 뒤에도 마지막 모션/시간을 유지한다. 가중치가 0이므로 늦은 복제로 재생되지 않는다.
	Playback.Animation = HitReaction.Animation;
	const float Age = GetHitFeedbackServerTime() - HitReaction.StartServerTime;
	Playback.Position = FMath::Clamp(Age, 0.0f, HitReaction.Duration);
	if (Age < 0.0f || Age >= HitReaction.Duration) return Playback;
	const float BlendIn = HitReactionBlendInSeconds > 0.0f ? Age / HitReactionBlendInSeconds : 1.0f;
	const float BlendOut = HitReactionBlendOutSeconds > 0.0f ? (HitReaction.Duration - Age) / HitReactionBlendOutSeconds : 1.0f;
	Playback.Weight = FMath::Clamp(HitReaction.Weight, 0.0f, 1.0f)
		* FMath::Clamp(FMath::Min(BlendIn, BlendOut), 0.0f, 1.0f);
	return Playback;
}

void APDRangedEnemy::ApplyHitFeedback(const AActor* Attacker)
{
	if (!HasAuthority() || bDeathProcessed || !IsAlive()) return;
	const float Now = GetHitFeedbackServerTime();
	// 같은 프레임의 여러 펠릿도 최대 추가 퍼짐 한 번이다. 새 피격은 회복 시간만 갱신한다.
	HitAimPunchStartServerTime = Now;
	const float Cooldown = FMath::Max(HitReaction.Duration, FMath::Max(0.0f, HitFlinchCooldownSeconds));
	if ((HitReaction.StartServerTime >= 0.0f && Now - HitReaction.StartServerTime < Cooldown) ||
		HitReactionStrength <= 0.0f) return;

	const USkeletalMesh* MeshAsset = GetMesh() ? GetMesh()->GetSkeletalMeshAsset() : nullptr;
	const auto IsUsable = [MeshAsset](const UAnimSequence* Animation)
	{
		return IsValid(Animation) && MeshAsset && Animation->GetSkeleton() &&
			Animation->GetSkeleton() == MeshAsset->GetSkeleton() &&
			Animation->GetAdditiveAnimType() == AAT_LocalSpaceBase && Animation->IsValidAdditive() &&
			FMath::IsFinite(Animation->GetPlayLength()) && Animation->GetPlayLength() > 0.0f;
	};
	const FVector ToAttacker = IsValid(Attacker) ? (Attacker->GetActorLocation() - GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
	const bool bFromBehind = FVector::DotProduct(GetActorForwardVector(), ToAttacker) < 0.0f;
	UAnimSequence* Animation = bFromBehind && IsUsable(BackHitReactionAnimation) ? BackHitReactionAnimation.Get() : nullptr;
	if (!Animation)
	{
		TArray<UAnimSequence*, TInlineAllocator<4>> Candidates;
		for (UAnimSequence* Candidate : FrontHitReactionAnimations)
		{
			if (IsUsable(Candidate)) Candidates.Add(Candidate);
		}
		if (Candidates.IsEmpty()) return; // 모션이 미설정이어도 위의 정확도 저하는 유지한다.
		Animation = Candidates[FMath::RandRange(0, Candidates.Num() - 1)];
	}

	const UPDHeldItemComponent* HeldItems = GetHeldItemComponent();
	const APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDWeaponMagazineComponent* Magazine = Item ? Item->GetMagazineComponent() : nullptr;
	const float Scale = Magazine && Magazine->IsReloading() ? FMath::Clamp(ReloadFlinchScale, 0.0f, 1.0f) : 1.0f;
	const float Weight = FMath::Clamp(HitReactionStrength, 0.0f, 1.0f) * Scale;
	if (Weight <= 0.0f) return;
	HitReaction.StartServerTime = Now;
	HitReaction.Duration = Animation->GetPlayLength();
	HitReaction.Animation = Animation;
	HitReaction.Weight = Weight;
	ForceNetUpdate();
}

void APDRangedEnemy::SetInvestigationScan(const float InYaw, const bool bEnabled)
{
	if (!HasAuthority()) return;
	bInvestigationScanActive = bEnabled;
	InvestigationScanYaw = bEnabled ? InYaw : 0.0f;
}

float APDRangedEnemy::GetCoverHalfHeight(const EPDAICoverPosture Posture) const
{
	const UCapsuleComponent* Defaults = GetClass()->GetDefaultObject<APDRangedEnemy>()->GetCapsuleComponent();
	const float Height = Posture == EPDAICoverPosture::Crouching
		? GetCharacterMovement()->GetCrouchedHalfHeight() : Defaults->GetUnscaledCapsuleHalfHeight();
	return FMath::Max(GetCapsuleComponent()->GetUnscaledCapsuleRadius(), Height)
		* GetCapsuleComponent()->GetShapeScale();
}

bool APDRangedEnemy::CanOccupyCoverPosture(const FVector& FloorLocation, const EPDAICoverPosture Posture) const
{
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const float HalfHeight = GetCoverHalfHeight(Posture);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDAICoverPosture), false, this);
	TArray<AActor*> Attached;
	GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	// Small inset avoids treating floor contact as penetration.
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(
		FMath::Max(1.0f, Capsule->GetScaledCapsuleRadius() - 1.0f), FMath::Max(1.0f, HalfHeight - 1.0f));
	return !GetWorld()->OverlapBlockingTestByChannel(FloorLocation + FVector(0, 0, HalfHeight),
		FQuat::Identity, Capsule->GetCollisionObjectType(), Shape, Params,
		FCollisionResponseParams(Capsule->GetCollisionResponseToChannels()));
}

void APDRangedEnemy::RequestCoverPosture(const EPDAICoverPosture Posture)
{
	if (!HasAuthority()) return;
	if (Posture == EPDAICoverPosture::Crouching && IsAlive()) Crouch();
	else UnCrouch();
}

bool APDRangedEnemy::HasCoverPosture(const EPDAICoverPosture Posture) const
{
	const bool bCrouching = Posture == EPDAICoverPosture::Crouching;
	return bIsCrouched == bCrouching && GetCharacterMovement()->bWantsToCrouch == bCrouching;
}

void APDRangedEnemy::SetCoverHold(const bool bHold)
{
	if (!HasAuthority() || bCoverHold == bHold) return;
	bCoverHold = bHold;
	OnCoverHoldChanged.Broadcast(bHold);
}

void APDRangedEnemy::SetCoverFallbackActive(const bool bActive)
{
	if (!HasAuthority() || bCoverFallback == bActive) return;
	bCoverFallback = bActive;
	// 이동 실패로 제자리 교전으로 돌아오면, 빈 탄창을 이 자리에서 재장전한다.
	if (bActive && !bCoverHold) OnCoverHoldChanged.Broadcast(false);
}

void APDRangedEnemy::BeginPlay()
{
	PatrolOrigin = GetActorLocation();
	bPatrolOriginSet = true;
	Super::BeginPlay();
	if (UPDHealthComponent* Health = GetHealthComponent())
	{
		Health->OnLifeStateChanged.AddDynamic(this, &ThisClass::HandleLifeStateChanged);
		Health->OnRagdollStarted.AddUObject(this, &ThisClass::HandleRagdollStarted);
		// 초기 복제로 사망/래그돌 처리가 BeginPlay보다 먼저 끝난 경우도 정리한다.
		if (Health->IsDead()) HandleLifeStateChanged(EPDLifeState::Dead, EPDLifeState::Dead);
		if (Health->HasStartedRagdoll()) HandleRagdollStarted();
	}
	if (HasAuthority())
	{
		if (const UPDAbilitySystemComponent* PDAbilitySystem = GetPDAbilitySystemComponent())
		{
			if (const UPDHealthAttributeSet* HealthSet = PDAbilitySystem->GetSet<UPDHealthAttributeSet>())
			{
				HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
			}
		}
		// 기반 클래스가 ASC Avatar를 초기화한 뒤 장비를 맞춘다. 이미 맞춰져 있으면 바뀌지 않는다.
		AIEquipment->RefreshEquipment();
	}
}

void APDRangedEnemy::HandleDamaged(const FPDDamageEvent& Event)
{
	if (!HasAuthority() || bDeathProcessed || !IsAlive() || Event.Damage <= 0.0f || Event.NewHealth <= 0.0f) return;
	const APlayerState* AttackerPlayerState = Cast<APlayerState>(Event.Instigator);
	AActor* Attacker = AttackerPlayerState ? AttackerPlayerState->GetPawn() : Cast<APawn>(Event.Instigator);
	if (!IsValid(Attacker) && IsValid(Event.EffectCauser)) Attacker = Event.EffectCauser->GetOwner();
	ApplyHitFeedback(Attacker);
	if (APDRangedEnemyController* AIController = Cast<APDRangedEnemyController>(GetController()))
	{
		AIController->RecordHitDirection(Attacker);
	}
}

void APDRangedEnemy::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	AIWeaponControl->GrantAttackAbility(AttackAbilityClass);
	if (HasAuthority()) AIEquipment->RefreshEquipment();
}

void APDRangedEnemy::BeginEngagement()
{
	if (!HasAuthority() || !IsAlive() || bEngagementActive) return;
	bEngagementActive = true;
	bWarningShotFiredThisEngagement = false;
}

void APDRangedEnemy::EndEngagement()
{
	if (!HasAuthority()) return;
	bEngagementActive = false;
	bWarningShotFiredThisEngagement = false;
	bAllyAlertSentThisEngagement = false;
	bJoinedByAllyAlertThisEngagement = false;
}

bool APDRangedEnemy::StartAttack(AActor* NewTarget)
{
	if (!HasAuthority() || !IsAlive() || !IsValid(NewTarget) || !AttackAbilityClass) return false;
	bCoverFallback = false;
	if (AttackTarget != NewTarget)
	{
		bOpeningBurstCompleted = false;
		AttackTarget = NewTarget;
		BP_AimTargetChanged(NewTarget);
	}
	// 교전 첫 경고는 경고음 대신 공격 능력이 경고사격으로 한다.
	const bool bActivated = AIWeaponControl->ActivateAttackAbility(AttackAbilityClass);
	if (!bActivated)
	{
		AttackTarget = nullptr;
		BP_AimTargetChanged(nullptr);
	}
	return bActivated;
}

void APDRangedEnemy::StopAttack()
{
	if (!HasAuthority()) return;
	RequestCoverPosture(EPDAICoverPosture::Standing);
	AIWeaponControl->CancelAttackAbility(AttackAbilityClass);
	AttackTarget = nullptr;
	bOpeningBurstCompleted = false;
	BP_AimTargetChanged(nullptr);
}

void APDRangedEnemy::RecordDamage(AActor* DamageSource, float AppliedDamage)
{
	if (!HasAuthority() || bDeathProcessed || !IsValid(DamageSource) || AppliedDamage <= 0.0f) return;
	LastDamageSource = DamageSource;
	DamageContributions.FindOrAdd(TWeakObjectPtr<AActor>(DamageSource)) += AppliedDamage;
	OnEnemyDamaged.Broadcast(DamageSource, AppliedDamage);
}

void APDRangedEnemy::NotifyProjectDeath(AActor* Killer)
{
	if (!HasAuthority() || bDeathProcessed) return;
	if (IsValid(Killer)) LastDamageSource = Killer;
	if (UPDHealthComponent* Health = GetHealthComponent())
	{
		Health->Kill(Killer, nullptr);
	}
}

void APDRangedEnemy::HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState)
{
	if (NewState != EPDLifeState::Dead) return;
	if (HasAuthority() && !bDeathProcessed)
	{
		bDeathProcessed = true;
		HitAimPunchStartServerTime = -1.0f;
		HitReaction = FPDRangedHitReactionState();
		StopAttack();
		OnEnemyDied.Broadcast(LastDamageSource.Get());
		BP_OnDied();
	}
	// 클라이언트에서도 Actor 틱만 중단한다. 사망 모션의 메시 틱/타이머는 유지한다.
	SetActorTickEnabled(false);
}

void APDRangedEnemy::HandleRagdollStarted()
{
	const UPDHealthComponent* Health = GetHealthComponent();
	USkeletalMeshComponent* Driver = GetMesh();
	USkeletalMeshComponent* Body = Health ? Health->GetRagdollMesh() : nullptr;
	if (Health && Health->IsDead() && Driver && Body && Body != Driver)
	{
		Driver->SetComponentTickEnabled(false);
	}
}
