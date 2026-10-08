#include "PDRangedEnemy.h"
#include "PDAIRangedAttackAbility.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Character/PDHealthComponent.h"
#include "Abilities/GameplayAbility.h"

APDRangedEnemy::APDRangedEnemy(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bReplicates = true;
	AttackAbilityClass = UPDAIRangedAttackAbility::StaticClass();
}

void APDRangedEnemy::BeginPlay()
{
	Super::BeginPlay();
	if (UPDHealthComponent* Health = GetHealthComponent())
	{
		Health->OnLifeStateChanged.AddDynamic(this, &ThisClass::HandleLifeStateChanged);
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
}

bool APDRangedEnemy::StartAttack(AActor* NewTarget)
{
	if (!HasAuthority() || !IsAlive() || !IsValid(NewTarget) || !AttackAbilityClass) return false;
	UPDAbilitySystemComponent* PDAbilitySystem = GetPDAbilitySystemComponent();
	if (!PDAbilitySystem) return false;
	if (AttackTarget != NewTarget)
	{
		AttackTarget = NewTarget;
		BP_AimTargetChanged(NewTarget);
	}
	if (const FGameplayAbilitySpec* Spec = PDAbilitySystem->FindAbilitySpecFromClass(AttackAbilityClass))
	{
		if (Spec->IsActive()) return true; // 표적만 교체하고 진행 중인 준비는 유지한다.
	}
	const bool bActivated = PDAbilitySystem->TryActivateAbilityByClass(AttackAbilityClass);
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
	UPDAbilitySystemComponent* PDAbilitySystem = GetPDAbilitySystemComponent();
	if (AttackAbilityClass && PDAbilitySystem)
	{
		if (const FGameplayAbilitySpec* Spec = PDAbilitySystem->FindAbilitySpecFromClass(AttackAbilityClass))
		{
			PDAbilitySystem->CancelAbilityHandle(Spec->Handle);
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
