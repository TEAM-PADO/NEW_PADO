#pragma once
#include "CoreMinimal.h"
#include "AI/PDTemporaryAICharacterBase.h"
#include "AbilitySystemInterface.h"
#include "PDRangedEnemy.generated.h"

class UAbilitySystemComponent;
class UGameplayAbility;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDAIEnemyDamaged, AActor*, DamageSource, float, AppliedDamage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDAIEnemyDied, AActor*, Killer);

/** 임시 Base를 상속한다. 실제 공통 Base가 도입되면 상속·ASC 연결을 교체한다. */
UCLASS()
class PADO_API APDRangedEnemy : public APDTemporaryAICharacterBase, public IAbilitySystemInterface
{
	GENERATED_BODY()
public:
	APDRangedEnemy();
	AActor* GetPatrolRoute() const { return PatrolRoute; }
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void BeginPlay() override;
	bool StartAttack(AActor* NewTarget);
	void StopAttack();
	AActor* GetAttackTarget() const { return AttackTarget; }
	/** 실제 피해 시스템이 들어오면 확정된 피해량을 서버에서 전달한다. */
	void RecordDamage(AActor* DamageSource, float AppliedDamage);
	/** 임시 상태를 사망으로 바꾸고 알린다. 실제 Health 합류 후 사망 확정 이벤트에 연결한다. */
	void NotifyProjectDeath(AActor* Killer);
	UPROPERTY(BlueprintAssignable, Category="AI Test|Combat") FPDAIEnemyDied OnEnemyDied;
	UPROPERTY(BlueprintAssignable, Category="AI Test|Combat") FPDAIEnemyDamaged OnEnemyDamaged;
protected:
	/** 레벨에 배치한 순찰 경로. Spline Component를 포함해야 한다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="AI Test|Patrol")
	TObjectPtr<AActor> PatrolRoute = nullptr;

	/** 엔진 기본 ASC를 사용하는 임시 공격 연결. PADO의 ASC로 교체할 지점. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|GAS") TObjectPtr<UAbilitySystemComponent> OwnedAbilitySystem;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|GAS") TSubclassOf<UGameplayAbility> AttackAbilityClass;
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Combat") TObjectPtr<AActor> AttackTarget;
	bool bDeathProcessed = false;
	bool bHasAnnouncedFirstEngagement = false;
	TMap<TWeakObjectPtr<AActor>, float> DamageContributions;
	TWeakObjectPtr<AActor> LastDamageSource;
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_AimTargetChanged(AActor* NewTarget);
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_FirstEngagement();
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Combat") void BP_OnDied();
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_OnShotFired();
public:
	void NotifyShotFired() { BP_OnShotFired(); }
};
