#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PDRangedTacticTypes.h"
#include "PDRangedEnemyController.generated.h"

class APDRangedEnemy;
class UAIPerceptionComponent;
class UPDAISearchSweepComponent;
class UPDAIThreatMemoryComponent;
class UPDRangedBrainComponent;
struct FAIStimulus;

/**
 * 원거리 적의 두뇌.
 * - 기억(UPDAIThreatMemoryComponent): 본 것·들은 것·맞은 것을 오차와 함께 기억한다.
 * - 판단(UPDRangedBrainComponent): 상황(FPDRangedSituation)을 보고 행동 후보 중 하나를 고른다.
 * - 사격(APDRangedEnemy의 사격 능력): 후보가 내린 사격 지시(FPDRangedFireOrder)를 따라 반응·조준·연사한다.
 * 서버에서만 판단한다. 클라이언트에는 이동과 애니메이션용 상태만 복제된다.
 */
UCLASS()
class PADO_API APDRangedEnemyController : public AAIController
{
	GENERATED_BODY()

public:
	APDRangedEnemyController();

	// ---- 다른 시스템(약탈자 등)이 쓰는 진입점 ----

	/** 지금 확정해서 보고 있는 주 위협. 없으면 nullptr. */
	AActor* GetCurrentTarget() const { return CurrentTarget; }
	/** 몸이 맞았다(피해량 포함). */
	void NotifyDamaged(AActor* Attacker, float Damage);
	/** Attacker 쪽에서 공격받았다(피해량 없이). 근접 탄 등 외부 인식이 쓴다. */
	void RecordHitDirection(AActor* Attacker);
	/** 동료가 위협 위치를 알려 준다(서버). SenderError는 알려 준 동료가 가진 위치 오차다. 받아들였으면 참이다. */
	bool ReceiveAllyAlert(const APawn& Sender, AActor& Target, const FVector& SeenLocation, float SenderError = 0.0f);
	/** 내가 쐈다(사격 능력이 발마다 부른다). 가까운 동료가 듣고 잠시 뒤 내가 아는 위협을 전해 받는다. */
	void NotifyAlliesOfOwnShot();
	/** 동료 Shooter의 총성을 들었다. 잠시 뒤 그 동료가 아는 위협을 전해 받는다. */
	void HearAllyGunfire(APDRangedEnemyController& Shooter);

	// ---- 같은 위협을 상대하는 동료끼리 보는 역할 ----

	void SetSquadRole(EPDRangedSquadRole NewRole, AActor* Threat, const FVector& Goal);
	void ClearSquadRole();
	EPDRangedSquadRole GetSquadRole() const { return SquadRole; }
	const AActor* GetSquadRoleThreat() const { return SquadRoleThreat.Get(); }
	const FVector& GetSquadRoleGoal() const { return SquadRoleGoal; }

	UFUNCTION(BlueprintNativeEvent, Category="AI Test")
	bool IsHostile(AActor* Candidate) const;
	virtual bool IsHostile_Implementation(AActor* Candidate) const;

	// ---- 판단 후보와 사격 능력이 쓰는 것 ----

	APDRangedEnemy* GetEnemy() const;
	UPDAIThreatMemoryComponent* GetThreatMemory() const { return ThreatMemory; }
	UPDRangedBrainComponent* GetBrain() const { return Brain; }
	UPDAISearchSweepComponent* GetSearchSweep() const { return SearchSweep; }
	const FPDRangedSituation& GetSituation() const { return Situation; }

	/** 위협을 바라본다(몸은 그쪽, 이동은 옆·뒤 걸음). */
	void LookAtActor(AActor* Actor);
	/** 점을 바라본다(몸은 그쪽, 이동은 옆·뒤 걸음). */
	void LookAtPoint(const FVector& Point);
	/** 가는 쪽을 본다. */
	void LookAlongMovement();
	/** 머리를 좌우로 천천히 돌려 살핀다(몸 방향 기준). */
	void BeginHeadScan(float AmplitudeDegrees = 45.0f);
	void EndHeadScan();

	void SetFireOrder(const FPDRangedFireOrder& Order) { FireOrder = Order; }
	const FPDRangedFireOrder& GetFireOrder() const { return FireOrder; }
	/** 경로 이동을 요청한다. 성공하면 요청 ID(이미 도착해 있으면 AnyRequest), 실패면 InvalidRequest. */
	FAIRequestID MoveToPoint(const FVector& Goal, float AcceptanceRadius, EPDRangedMovePace Pace);
	bool IsMoveActive(FAIRequestID RequestID) const;
	/** MoveToPoint로 가고 있는 곳. 이동 중이 아니면 false. 다른 원거리 적이 자리를 고를 때 피한다. */
	bool GetActiveMoveGoal(FVector& OutGoal) const;

	/** 사격 능력이 정한 조준점과 흔들림. GetPlayerViewPoint(사격 판정 시점)가 읽는다. */
	void SetShotAim(const FVector& Point, const FRotator& Offset);
	void ClearShotAim();
	/** 지금 눈에서 맞힐 수 있는 부위를 고른다(PDAIAim). bFromMuzzle이면 실제 총구에서도 막히지 않는 부위만 고른다. 없으면 false. */
	bool FindFireLine(const AActor& Target, FName& OutBone, bool bFromMuzzle = false) const;
	/**
	 * 사격 능력이 '총을 들고 쏠 곳을 향했다'를 알린다. 켜져 있는 동안 총구가 막혔는지를 사선 판정에 넣는다.
	 * 총을 내린 자세의 총구는 사선 판정에 쓸 수 없다.
	 */
	void SetShotCheckActive(bool bActive);
	/**
	 * 사격 능력이 점사 하나를 마쳤다(다 쐈거나 끊었다). 다음 사선 갱신에서 겨눌 부위를 새로 고른다.
	 * 그 전까지는 고른 부위가 가려지지 않는 한 계속 겨눈다. 갱신마다 부위를 바꾸면 조준점이 튀어, 가까운 표적일수록
	 * 조준 오차가 크게 올라 쏘지 못한다. 사냥꾼처럼 공격 한 묶음(점사와 그 뒤 쉬는 동안) 동안 한 부위를 겨눈다.
	 */
	void ReleaseFireBone() { HeldFireBone = NAME_None; }
	virtual void GetPlayerViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;
	virtual FVector GetFocalPointOnActor(const AActor* Actor) const override;

	/** 디버그·시연용 요약: 현재 행동과 세부 상태, 후보 점수, 경계 수준, 주 위협의 상태·인지·신뢰도. */
	UFUNCTION(BlueprintPure, Category="AI Test|Debug")
	FString GetDebugSummary() const;

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDRangedEnemyKnowledgeTest;
	friend class FPDRangedEnemyDownedTargetTest;
	friend class FPDRangedEnemyDamageAggroTest;
	friend class FPDRangedEnemyTurnToShooterTest;
	friend class FPDRangedEnemyTurnNewShotTest;
	friend class FPDRangedEnemyCheckOtherTest;
#endif
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);
	UFUNCTION()
	void OnControlledEnemyDied(AActor* Killer);
	void HandleThreatEvent(AActor* Threat, EPDAIThreatEvent Event);

	/** 기억에서 주 위협을 고르고 상황을 다시 채운다. */
	void RefreshSituation();
	/** 최근 받은 피해를 주 위협 점수로 바꾼다(최대 체력 1%마다 DamageAggroPerPercent, 최대 MaxDamageAggro). */
	float GetDamageAggro(float RecentDamage, float MaxHealth) const;
	/** 지금 주 위협에 더하는 점수. 보이는 동안은 CurrentThreatBonus, 보이지 않으면 마지막으로 보거나 맞은 뒤 UnseenBonusFadeSeconds에 걸쳐 0이 된다. */
	float GetCurrentThreatBonus(const FPDAIThreatRecord& Record, double Time) const;
	/** 추정 위치가 내 시야각 밖인가(몸을 돌려야 볼 수 있는가). 기억 컴포넌트의 시야각·가까이 느끼는 거리와 같게 잰다. */
	bool IsOutOfView(const FVector& Location) const;
	/** 지금 위협까지 사선을 확인한다(선 검사가 많아 시야 갱신 주기에만 한다). */
	void RefreshFireLine();
	/** 지금 자리가 주 위협 쪽에서 가려지는지 잰다(시야 갱신 주기). */
	void RefreshCover();
	void SendAllyAlert(AActor* Target);
	/** 같은 위협을 RepeatSeconds 안에 다시 알리지 않는다. 지연 뒤 알린다. */
	void QueueAllyShare(AActor* Threat, TMap<TWeakObjectPtr<AActor>, double>& LastTimes, float RepeatSeconds);
	/** 때가 된 알림과 동료 총성으로 받을 정보를 처리한다. */
	void ProcessAllyQueues();
	float RandomAllyDelay() const;
	void UpdateHeadScan();
	void SetCombatRotation(bool bFaceFocus);
	void DrawDebug() const;
	void ShutdownBrain();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UAIPerceptionComponent> Perception;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UPDAIThreatMemoryComponent> ThreatMemory;
	/** 행동 후보와 후보별 조정값. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UPDRangedBrainComponent> Brain;
	/** 확인하러 간 자리 주변을 돌아보는 이동. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UPDAISearchSweepComponent> SearchSweep;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Target")
	TObjectPtr<AActor> CurrentTarget;

	/** 시야 갱신 주기(최소~최대 무작위). 여러 적이 같은 프레임에 몰리지 않게 흔든다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Sense", meta=(Units="s"))
	FVector2D SenseIntervalSeconds = FVector2D(0.1, 0.15);
	/** 주 위협 점수에 최근 받은 피해를 더한다: 최대 체력 1%마다 이 값. 많이 때리는 쪽을 먼저 상대한다(어그로). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Threat", meta=(ClampMin="0"))
	float DamageAggroPerPercent = 1.0f;
	/** 피해로 더하는 주 위협 점수의 최대값. 보이는 위협 기본 점수는 100 - 거리(m)다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Threat", meta=(ClampMin="0"))
	float MaxDamageAggro = 40.0f;
	/** 주 위협을 바꾼 뒤 이 시간 동안은 다시 바꾸지 않는다(두 위협 사이를 오가지 않게). 지금 주 위협이 쓰러지거나 기억에서 사라지면 예외다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Threat", meta=(ClampMin="0", Units="s"))
	float ThreatSwitchHoldSeconds = 2.0f;
	/** 지금 주 위협에 더하는 점수. 점수가 비슷한 위협 사이를 오가지 않게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Threat", meta=(ClampMin="0"))
	float CurrentThreatBonus = 12.0f;
	/** 주 위협이 보이지 않으면 CurrentThreatBonus가 이 시간에 걸쳐 0이 된다(숨은 상대를 계속 붙들지 않게). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Threat", meta=(ClampMin="0.1", Units="s"))
	float UnseenBonusFadeSeconds = 4.0f;
	/** 눈에서는 보이지만 총구가 막힌 것이 이 시간을 넘으면 사선이 없는 것으로 본다(자리를 옮긴다). 짧게 스치는 막힘은 넘긴다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Threat", meta=(ClampMin="0", Units="s"))
	float ShotBlockedToleranceSeconds = 0.4f;
	/** 주 위협이 아닌 보이지 않는 위협이 이 시간 안에 나를 쐈으면 옆 위협으로 본다(돌아보기·엄폐 판단). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Threat", meta=(ClampMin="0", Units="s"))
	float SideShooterMemorySeconds = 6.0f;
	/** 직접 확정한 위협을 이 반경 안 원거리 적에게 알린다(발견한 적 위치 기준). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Ally Alert", meta=(ClampMin="0.0", Units="cm"))
	float AllyAlertRadiusCm = 1500.0f;
	/** 발견에서 알리기까지의 지연(최소~최대 무작위). 사람이 외치기까지 걸리는 시간이다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Ally Alert", meta=(Units="s"))
	FVector2D AllyAlertDelaySeconds = FVector2D(0.4, 1.2);
	/** 같은 위협을 다시 알리기까지의 최소 간격. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Ally Alert", meta=(ClampMin="0", Units="s"))
	float AllyAlertRepeatSeconds = 20.0f;
	/** 보이지 않는 곳에서 맞았을 때(쏜 쪽)·교전 중 놓쳤을 때(마지막으로 본 곳) 같은 위협을 다시 알리기까지의 최소 간격. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Ally Alert", meta=(ClampMin="0", Units="s"))
	float ShareRepeatSeconds = 6.0f;
	/** 내가 쏘는 소리를 이 거리 안의 동료가 듣고, 잠시 뒤 내가 아는 위협을 전해 받는다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Ally Alert", meta=(ClampMin="0", Units="cm"))
	float AllyGunshotHearingCm = 4000.0f;
	/** 같은 동료의 총성으로 다시 정보를 받기까지의 최소 간격(쏘는 쪽도 이 간격으로만 알린다). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Ally Alert", meta=(ClampMin="0", Units="s"))
	float AllyGunshotRepeatSeconds = 3.0f;

	FPDRangedSituation Situation;
	FPDRangedFireOrder FireOrder;
	/** 이 시각까지는 주 위협을 바꾸지 않는다(ThreatSwitchHoldSeconds). */
	double ThreatHoldUntil = -1.0;
	/** 사격 능력이 총을 들고 쏠 곳을 향한 동안만 참이다(SetShotCheckActive). */
	bool bShotCheckActive = false;
	/** 눈에서는 보이지만 총구에서는 막힌 것이 이어지기 시작한 시각. 아니면 -1. */
	double ShotBlockedSince = -1.0;
	/** 지금 공격 묶음에서 겨누는 부위와 그 표적. 표적이 바뀌거나, ReleaseFireBone이 불리거나, 가려지면 새로 고른다. */
	FName HeldFireBone = NAME_None;
	TWeakObjectPtr<const AActor> HeldFireBoneTarget;
	/** 이 점을 지금 눈에서(bFromMuzzle이면 총구에서도) 맞힐 수 있는가. FindFireLine이 부위마다 하는 검사다. */
	bool IsFirePointReachable(const AActor& Target, const FVector& Point, bool bFromMuzzle) const;
	/** InOutBone을 그대로 맞힐 수 있으면 유지하고, 비었거나 가려졌으면 FindFireLine으로 새로 고른다. 맞힐 부위가 없으면 false. */
	bool KeepOrFindFireLine(const AActor& Target, FName& InOutBone, bool bFromMuzzle) const;
	int32 CachedNearbyAllies = 0;
	bool bCachedInCover = false;
	bool bCachedCoverNeedsCrouch = false;
	/** 엄폐 여부를 잰 기준 위협. */
	TWeakObjectPtr<AActor> CoverCheckThreat;
	FVector MoveGoal = FVector::ZeroVector;
	FAIRequestID MoveGoalId = FAIRequestID::InvalidRequest;
	/** 마지막으로 위협을 알고 있던 곳과 시각(기억에서 잊은 뒤에도 남긴다). */
	FVector LastAlarmLocation = FVector::ZeroVector;
	double LastAlarmTime = -1.0;
	float SenseElapsed = 0.0f;
	float NextSenseInterval = 0.12f;
	bool bShotAimActive = false;
	FVector ShotAimPoint = FVector::ZeroVector;
	FRotator ShotAimOffset = FRotator::ZeroRotator;
	bool bFaceFocus = false;
	bool bDefaultOrientToMovement = true;
	bool bDefaultUseControllerDesiredRotation = false;
	bool bHeadScanActive = false;
	float HeadScanAmplitude = 45.0f;
	double HeadScanStart = 0.0;
	float HeadScanDirection = 1.0f;
	TMap<TWeakObjectPtr<AActor>, double> AllyAlertTimes;
	TMap<TWeakObjectPtr<AActor>, double> DamageShareTimes;
	TMap<TWeakObjectPtr<AActor>, double> LostShareTimes;
	TMap<TWeakObjectPtr<APDRangedEnemyController>, double> AllyGunfireTimes;
	double LastShotShareTime = -1.0;
	struct FPendingAllyShare
	{
		TWeakObjectPtr<AActor> Target;
		double DueTime = 0.0;
	};
	/** 지연 뒤 동료에게 알릴 위협. */
	TArray<FPendingAllyShare> PendingShares;
	struct FPendingAllyPull
	{
		TWeakObjectPtr<APDRangedEnemyController> Ally;
		double DueTime = 0.0;
	};
	/** 총성을 들은 동료에게서 지연 뒤 위협 정보를 받는다. */
	TArray<FPendingAllyPull> PendingPulls;
	EPDRangedSquadRole SquadRole = EPDRangedSquadRole::None;
	TWeakObjectPtr<AActor> SquadRoleThreat;
	FVector SquadRoleGoal = FVector::ZeroVector;
};
