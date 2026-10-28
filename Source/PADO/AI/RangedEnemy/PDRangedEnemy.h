#pragma once
#include "CoreMinimal.h"
#include "AI/PDAICharacterBase.h"
#include "PADO/AbilitySystem/Interface/PDAimStateProvider.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDRangedEnemy.generated.h"

class UGameplayAbility;
class UPDAIEquipmentComponent;
class UPDCombatAttributeSet;
struct FPDDamageEvent;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDAIEnemyDamaged, AActor*, DamageSource, float, AppliedDamage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDAIEnemyDied, AActor*, Killer);

UCLASS()
class PADO_API APDRangedEnemy : public APDAICharacterBase, public IPDAimStateProvider
{
	GENERATED_BODY()
public:
	explicit APDRangedEnemy(const FObjectInitializer& ObjectInitializer);
	AActor* GetPatrolRoute() const { return PatrolRoute; }
	FVector GetPatrolOrigin() const { return bPatrolOriginSet ? PatrolOrigin : GetActorLocation(); }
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
	/**
	 * 교전 단위 경고사격 상태다. 일시적인 표적 상실·재발견은 같은 교전이고,
	 * 마지막 목격 위치 조사까지 끝나 순찰 상태로 돌아가면(EndEngagement) 다음 발견이 새 교전이다.
	 */
	bool HasFiredWarningShot() const { return bWarningShotFiredThisEngagement; }
	void MarkWarningShotFired() { bWarningShotFiredThisEngagement = true; }
	void EndEngagement() { bWarningShotFiredThisEngagement = false; }
	UPDAIEquipmentComponent* GetAIEquipmentComponent() const { return AIEquipment; }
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
	FVector PatrolOrigin = FVector::ZeroVector;
	bool bPatrolOriginSet = false;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|GAS") TSubclassOf<UGameplayAbility> AttackAbilityClass;
	/** 장비 방어 등급(머리·몸통)을 받는다. 공격력 기본값이 0이라 원거리 공격 피해는 그대로다. */
	UPROPERTY() TObjectPtr<UPDCombatAttributeSet> CombatAttributes;
	/** 장비 프리셋. BP 기본값과 배치 개체별로 지정한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Equipment") TObjectPtr<UPDAIEquipmentComponent> AIEquipment;
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Combat") TObjectPtr<AActor> AttackTarget;
	bool bDeathProcessed = false;
	/** 이번 교전에서 경고사격을 이미 쐈는가. 순찰로 돌아가 교전이 끝나면 풀린다. */
	bool bWarningShotFiredThisEngagement = false;
	bool bCombatAiming = false;
	UPROPERTY(Replicated, VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Investigation")
	float InvestigationScanYaw = 0.0f;
	bool bInvestigationScanActive = false;
	TMap<TWeakObjectPtr<AActor>, float> DamageContributions;
	TWeakObjectPtr<AActor> LastDamageSource;
	UFUNCTION()
	void HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
	void HandleDamaged(const FPDDamageEvent& Event);
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_AimTargetChanged(AActor* NewTarget);
	/** 더 이상 부르지 않는다(경고음 → 경고사격). BP의 이벤트 노드를 지운 뒤 함께 삭제한다. */
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_FirstEngagement();
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Combat") void BP_OnDied();
	UFUNCTION(BlueprintImplementableEvent, Category="AI Test|Signals") void BP_OnShotFired();
public:
	void NotifyShotFired() { BP_OnShotFired(); }
};
