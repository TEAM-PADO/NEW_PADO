#pragma once
#include "CoreMinimal.h"
#include "AI/PDAICharacterBase.h"
#include "PADO/AbilitySystem/Interface/PDAimStateProvider.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDRangedEnemy.generated.h"

class UGameplayAbility;
struct FGameplayEffectSpec;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDAIEnemyDamaged, AActor*, DamageSource, float, AppliedDamage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDAIEnemyDied, AActor*, Killer);

UCLASS()
class PADO_API APDRangedEnemy : public APDAICharacterBase, public IPDAimStateProvider
{
	GENERATED_BODY()
public:
	explicit APDRangedEnemy(const FObjectInitializer& ObjectInitializer);
	AActor* GetPatrolRoute() const { return PatrolRoute; }
	virtual void PossessedBy(AController* NewController) override;
	virtual void BeginPlay() override;
	virtual void GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	bool StartAttack(AActor* NewTarget);
	void StopAttack();
	void SetInvestigationScan(float InYaw, bool bEnabled);
	UFUNCTION(BlueprintPure, Category="AI Test|Investigation") float GetInvestigationScanYaw() const { return InvestigationScanYaw; }
	void SetCombatAiming(bool bEnabled) { bCombatAiming = bEnabled; }
	virtual EPDAimState GetAimState() const override { return bCombatAiming ? EPDAimState::Shouldered : EPDAimState::Idle; }
	AActor* GetAttackTarget() const { return AttackTarget; }
	/** 별도 피해 참여 집계가 확정한 피해량을 서버에서 전달한다. */
	void RecordDamage(AActor* DamageSource, float AppliedDamage);
	/** 테스트나 별도 즉사 규칙에서 공용 Health 경로로 사망시킨다. */
	void NotifyProjectDeath(AActor* Killer);
	UPROPERTY(BlueprintAssignable, Category="AI Test|Combat") FPDAIEnemyDied OnEnemyDied;
	UPROPERTY(BlueprintAssignable, Category="AI Test|Combat") FPDAIEnemyDamaged OnEnemyDamaged;
protected:
	/** 레벨에 배치한 순찰 경로. Spline Component를 포함해야 한다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="AI Test|Patrol")
	TObjectPtr<AActor> PatrolRoute = nullptr;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|GAS") TSubclassOf<UGameplayAbility> AttackAbilityClass;
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Combat") TObjectPtr<AActor> AttackTarget;
	bool bDeathProcessed = false;
	bool bHasAnnouncedFirstEngagement = false;
	bool bCombatAiming = false;
	UPROPERTY(Replicated, VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Investigation")
	float InvestigationScanYaw = 0.0f;
	bool bInvestigationScanActive = false;
	TMap<TWeakObjectPtr<AActor>, float> DamageContributions;
	TWeakObjectPtr<AActor> LastDamageSource;
	UFUNCTION()
	void HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
	void HandleDamaged(AActor* DamageInstigator, AActor* EffectCauser, const FGameplayEffectSpec& EffectSpec,
		float Damage, float OldHealth, float NewHealth);
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_AimTargetChanged(AActor* NewTarget);
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_FirstEngagement();
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Combat") void BP_OnDied();
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_OnShotFired();
public:
	void NotifyShotFired() { BP_OnShotFired(); }
};
