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
	/** 지금 눈에서 맞힐 수 있는 부위를 고른다(PDAIAim). 없으면 false. */
	bool FindFireLine(const AActor& Target, FName& OutBone) const;
	virtual void GetPlayerViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;
	virtual FVector GetFocalPointOnActor(const AActor* Actor) const override;

	/** 디버그·시연용 요약: 현재 행동과 세부 상태, 후보 점수, 경계 수준, 주 위협의 상태·인지·신뢰도. */
	UFUNCTION(BlueprintPure, Category="AI Test|Debug")
	FString GetDebugSummary() const;

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDRangedEnemyKnowledgeTest;
	friend class FPDRangedEnemyDownedTargetTest;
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
