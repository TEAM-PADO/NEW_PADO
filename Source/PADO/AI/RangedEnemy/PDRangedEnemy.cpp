#include "PDRangedEnemy.h"
#include "PDAIRangedAttackAbility.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "GameFramework/CharacterMovementComponent.h"

APDRangedEnemy::APDRangedEnemy()
{
	bReplicates = true;
	OwnedAbilitySystem = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));
	OwnedAbilitySystem->SetIsReplicated(true);
	AttackAbilityClass = UPDAIRangedAttackAbility::StaticClass();
}

void APDRangedEnemy::BeginPlay()
{
	Super::BeginPlay();
	OwnedAbilitySystem->InitAbilityActorInfo(this, this);
}

UAbilitySystemComponent* APDRangedEnemy::GetAbilitySystemComponent() const
{
	return OwnedAbilitySystem;
}

void APDRangedEnemy::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	OwnedAbilitySystem->InitAbilityActorInfo(this, this);
	if (HasAuthority() && AttackAbilityClass && !OwnedAbilitySystem->FindAbilitySpecFromClass(AttackAbilityClass))
	{
		OwnedAbilitySystem->GiveAbility(FGameplayAbilitySpec(AttackAbilityClass, 1));
	}
}

bool APDRangedEnemy::StartAttack(AActor* NewTarget)
{
	if (!HasAuthority() || !IsAlive() || !IsValid(NewTarget) || !AttackAbilityClass) return false;
	if (AttackTarget != NewTarget)
	{
		AttackTarget = NewTarget;
		BP_AimTargetChanged(NewTarget);
	}
	if (const FGameplayAbilitySpec* Spec = OwnedAbilitySystem->FindAbilitySpecFromClass(AttackAbilityClass))
	{
		if (Spec->IsActive()) return true; // 표적만 교체하고 진행 중인 준비는 유지한다.
	}
	const bool bActivated = OwnedAbilitySystem->TryActivateAbilityByClass(AttackAbilityClass);
	if (bActivated && !bHasAnnouncedFirstEngagement)
	{
		bHasAnnouncedFirstEngagement = true;
		BP_FirstEngagement();
	}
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
	if (AttackAbilityClass)
	{
		if (const FGameplayAbilitySpec* Spec = OwnedAbilitySystem->FindAbilitySpecFromClass(AttackAbilityClass))
		{
			OwnedAbilitySystem->CancelAbilityHandle(Spec->Handle);
		}
	}
	AttackTarget = nullptr;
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
	SetTemporaryLifeState(EPDTemporaryLifeState::Dead);
	bDeathProcessed = true;
	StopAttack();
	GetCharacterMovement()->DisableMovement();
	OnEnemyDied.Broadcast(IsValid(Killer) ? Killer : LastDamageSource.Get());
	BP_OnDied();
}
