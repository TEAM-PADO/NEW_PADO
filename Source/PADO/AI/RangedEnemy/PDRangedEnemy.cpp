#include "PDRangedEnemy.h"
#include "PDAIRangedAttackAbility.h"
#include "PDRangedEnemyController.h"
#include "Equipment/PDAIEquipmentComponent.h"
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

APDRangedEnemy::APDRangedEnemy(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bReplicates = true;
	GetCharacterMovement()->GetNavAgentPropertiesRef().bCanCrouch = true;
	AttackAbilityClass = UPDAIRangedAttackAbility::StaticClass();
	CombatAttributes = CreateDefaultSubobject<UPDCombatAttributeSet>(TEXT("CombatAttributes"));
	AIEquipment = CreateDefaultSubobject<UPDAIEquipmentComponent>(TEXT("AIEquipment"));
}

void APDRangedEnemy::GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	Super::GetActorEyesViewPoint(OutLocation, OutRotation);
	if (bInvestigationScanActive)
	{
		// AI Perception이 읽는 방향만 돌린다. 캐릭터 몸의 회전은 유지한다.
		OutRotation = GetActorRotation();
		OutRotation.Yaw += InvestigationScanYaw;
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

FRotator APDRangedEnemy::GetHitReactionRotation() const
{
	if (bDeathProcessed || !IsAlive() || HitReaction.StartServerTime < 0.0f || HitReaction.Duration <= 0.0f)
		return FRotator::ZeroRotator;
	const float Age = GetHitFeedbackServerTime() - HitReaction.StartServerTime;
	if (Age <= 0.0f || Age >= HitReaction.Duration) return FRotator::ZeroRotator;
	// 빠르게 움찔한 뒤 부드럽게 원래 포즈로 복귀한다. 수신 지연만큼 진행된 지점부터 표시한다.
	const float Progress = Age / HitReaction.Duration;
	const float Strength = Progress < 0.15f ? Progress / 0.15f
		: FMath::Square((1.0f - Progress) / 0.85f);
	return HitReaction.Rotation * Strength;
}

void APDRangedEnemy::ApplyHitFeedback(const AActor* Attacker)
{
	if (!HasAuthority() || bDeathProcessed || !IsAlive()) return;
	const float Now = GetHitFeedbackServerTime();
	// 같은 프레임의 여러 펠릿도 최대 추가 퍼짐 한 번이다. 새 피격은 회복 시간만 갱신한다.
	HitAimPunchStartServerTime = Now;
	const float Cooldown = FMath::Max(HitReaction.Duration, FMath::Max(0.0f, HitFlinchCooldownSeconds));
	if ((HitReaction.StartServerTime >= 0.0f && Now - HitReaction.StartServerTime < Cooldown) ||
		HitFlinchDurationSeconds <= 0.0f || HitFlinchDegrees <= 0.0f) return;

	const UPDHeldItemComponent* HeldItems = GetHeldItemComponent();
	const APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDWeaponMagazineComponent* Magazine = Item ? Item->GetMagazineComponent() : nullptr;
	const float Scale = Magazine && Magazine->IsReloading() ? FMath::Clamp(ReloadFlinchScale, 0.0f, 1.0f) : 1.0f;
	FVector Away = IsValid(Attacker) ? GetActorLocation() - Attacker->GetActorLocation() : -GetActorForwardVector();
	Away.Z = 0.0f;
	if (!Away.Normalize()) Away = -GetActorForwardVector();
	// 적용할 원본 메시의 Component Space로 변환한다. 손/총만 돌리지 않고 상체 전체를 기울인다.
	const FQuat MeshRotation = GetMesh() ? GetMesh()->GetComponentQuat() : GetActorQuat();
	const FVector TiltAxis = FVector::CrossProduct(FVector::UpVector, MeshRotation.UnrotateVector(Away)).GetSafeNormal();
	HitReaction.StartServerTime = Now;
	HitReaction.Duration = HitFlinchDurationSeconds;
	HitReaction.Rotation = FQuat(TiltAxis, FMath::DegreesToRadians(FMath::Clamp(HitFlinchDegrees, 0.0f, 15.0f) * Scale)).Rotator();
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
	UPDAbilitySystemComponent* PDAbilitySystem = GetPDAbilitySystemComponent();
	if (HasAuthority() && PDAbilitySystem && AttackAbilityClass && !PDAbilitySystem->FindAbilitySpecFromClass(AttackAbilityClass))
	{
		PDAbilitySystem->GiveAbility(FGameplayAbilitySpec(AttackAbilityClass, 1));
	}
	if (HasAuthority()) AIEquipment->RefreshEquipment();
}

bool APDRangedEnemy::StartAttack(AActor* NewTarget)
{
	if (!HasAuthority() || !IsAlive() || !IsValid(NewTarget) || !AttackAbilityClass) return false;
	bCoverFallback = false;
	UPDAbilitySystemComponent* PDAbilitySystem = GetPDAbilitySystemComponent();
	if (!PDAbilitySystem) return false;
	if (AttackTarget != NewTarget)
	{
		bOpeningBurstCompleted = false;
		AttackTarget = NewTarget;
		BP_AimTargetChanged(NewTarget);
	}
	if (const FGameplayAbilitySpec* Spec = PDAbilitySystem->FindAbilitySpecFromClass(AttackAbilityClass))
	{
		if (Spec->IsActive()) return true; // 표적만 교체하고 진행 중인 준비는 유지한다.
	}
	// 교전 첫 경고는 경고음 대신 공격 능력이 경고사격으로 한다.
	const bool bActivated = PDAbilitySystem->TryActivateAbilityByClass(AttackAbilityClass);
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
	UPDAbilitySystemComponent* PDAbilitySystem = GetPDAbilitySystemComponent();
	if (AttackAbilityClass && PDAbilitySystem)
	{
		if (const FGameplayAbilitySpec* Spec = PDAbilitySystem->FindAbilitySpecFromClass(AttackAbilityClass))
		{
			PDAbilitySystem->CancelAbilityHandle(Spec->Handle);
		}
	}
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
	if (!HasAuthority() || NewState != EPDLifeState::Dead || bDeathProcessed) return;
	bDeathProcessed = true;
	HitAimPunchStartServerTime = -1.0f;
	HitReaction = FPDRangedHitReactionState();
	StopAttack();
	OnEnemyDied.Broadcast(LastDamageSource.Get());
	BP_OnDied();
}
