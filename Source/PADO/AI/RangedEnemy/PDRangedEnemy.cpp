#include "PDRangedEnemy.h"
#include "PDAIRangedAttackAbility.h"
#include "PDRangedEnemyController.h"
#include "Equipment/PDAIEquipmentComponent.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/Character/PDHealthComponent.h"
#include "Abilities/GameplayAbility.h"
#include "GameFramework/PlayerState.h"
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
	if (!HasAuthority() || !IsAlive() || Event.Damage <= 0.0f || Event.NewHealth <= 0.0f) return;
	const APlayerState* AttackerPlayerState = Cast<APlayerState>(Event.Instigator);
	AActor* Attacker = AttackerPlayerState ? AttackerPlayerState->GetPawn() : Cast<APawn>(Event.Instigator);
	if (!IsValid(Attacker) && IsValid(Event.EffectCauser)) Attacker = Event.EffectCauser->GetOwner();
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
	StopAttack();
	OnEnemyDied.Broadcast(LastDamageSource.Get());
	BP_OnDied();
}
