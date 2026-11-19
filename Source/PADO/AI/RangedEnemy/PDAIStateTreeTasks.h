#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "StateTreeConditionBase.h"
#include "PDAICoverTypes.h"
#include "PDAIStateTreeTasks.generated.h"

class APDRangedEnemyController;
class APDRangedEnemy;
class USplineComponent;
class UCharacterMovementComponent;

enum class EPDAIHitCoverPhase : uint8 { WaitingForSearch, Moving, ChangingPosture, Guarding, Searching, Alerting };

USTRUCT()
struct FPDAIObserveData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemyController> Controller;
	UPROPERTY(EditAnywhere, Category="Output") bool bHasVisibleTarget = false;
	UPROPERTY(EditAnywhere, Category="Output") bool bHasNoise = false;
	UPROPERTY(EditAnywhere, Category="Output") FVector NoiseLocation = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Category="Output") bool bHasLastSeenLocation = false;
	UPROPERTY(EditAnywhere, Category="Output") FVector LastSeenLocation = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Category="Output") bool bHasHitDirection = false;
	UPROPERTY(EditAnywhere, Category="Output") FVector HitDirectionLocation = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Category="Output") bool bHitCoverSearchPending = false;
	UPROPERTY(EditAnywhere, Category="Output") bool bHasHitCover = false;
	UPROPERTY(EditAnywhere, Category="Output") bool bHitCoverSearchFailed = false;
	UPROPERTY(EditAnywhere) FStateTreeDelegateDispatcher OnDecisionChanged;
	FDelegateHandle ListenerHandle;
};

USTRUCT(meta=(DisplayName="Observe AI Decision", Category="AI Test"))
struct FPDAIObserveTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAIObserveData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDAIObserveTask() { bShouldCallTick = false; bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDAIPatrolData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemyController> Controller;
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
	UPROPERTY(EditAnywhere, Category="Patrol", meta=(ClampMin="1.0")) float AcceptanceRadius = 100.0f;
	UPROPERTY(EditAnywhere, Category="Patrol", meta=(ClampMin="0.0")) float EndpointWaitSeconds = 1.0f;
	UPROPERTY(EditAnywhere, Category="Wander", meta=(ClampMin="100.0")) float WanderRadius = 900.0f;
	UPROPERTY(EditAnywhere, Category="Wander", meta=(ClampMin="0.0")) float MinWanderDistance = 250.0f;
	UPROPERTY(EditAnywhere, Category="Wander", meta=(ClampMin="0.0")) float MinWanderWaitSeconds = 2.0f;
	UPROPERTY(EditAnywhere, Category="Wander", meta=(ClampMin="0.0")) float MaxWanderWaitSeconds = 5.0f;
	TWeakObjectPtr<USplineComponent> PatrolSpline;
	bool bWandering = false;
	bool bWaitingToWander = false;
	float WanderWaitRemaining = 0.0f;
	int32 PointIndex = INDEX_NONE;
	int32 Direction = 1;
	int32 ConsecutiveMoveFailures = 0;
	float RemainingWaitSeconds = 0.0f;
	bool bWaitingAtEndpoint = false;
	FVector GoalLocation = FVector::ZeroVector;
};

/** 배치된 경로의 스플라인 점을 NavMesh 이동으로 왕복한다. */
USTRUCT(meta=(DisplayName="Patrol Spline Points", Category="AI Test"))
struct FPDAIPatrolTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAIPatrolData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDAIPatrolTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	static void AdvancePoint(FInstanceDataType& Data, int32 PointCount);
	static EStateTreeRunStatus RequestMove(FInstanceDataType& Data);
	static EStateTreeRunStatus RequestWanderMove(FInstanceDataType& Data);
	static void StartWanderWait(FInstanceDataType& Data);
};

USTRUCT()
struct FPDAIAttackData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemyController> Controller;
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
};

USTRUCT(meta=(DisplayName="Attack Visible Target", Category="AI Test"))
struct FPDAIAttackTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAIAttackData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDAIAttackTask() { bShouldCallTick = false; bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDAIHasCoverPointData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
};

/** 수동 지점 또는 EQS 결과에서 검증된 엄폐 위치 쌍이 준비되었는가. */
USTRUCT(meta=(DisplayName="Has Selected Cover", Category="AI Test"))
struct FPDAIHasCoverPointCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAIHasCoverPointData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};

/** EQS 결과를 기다리는 동안 InPlace에서 교전을 계속할 때 사용한다. */
USTRUCT(meta=(DisplayName="Is Cover Search Pending", Category="AI Test"))
struct FPDAICoverSearchPendingCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAIHasCoverPointData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};

USTRUCT(meta=(DisplayName="Has Cover Search Failed", Category="AI Test"))
struct FPDAICoverSearchFailedCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAIHasCoverPointData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};

USTRUCT()
struct FPDAICoverCycleData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
	/** 하위 Move To 태스크의 Destination에 연결한다. */
	UPROPERTY(EditAnywhere, Category="Output") FVector HideLocation = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Category="Output") FVector FireLocation = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Category="Output") EPDAICoverPosture HidePosture = EPDAICoverPosture::Standing;
	uint32 CoverRevision = 0;
	TWeakObjectPtr<APDRangedEnemyController> CoverController;
	bool bStarted = false;
};

/**
 * 엄폐 주기 상태(부모)에 둔다. 검증된 숨는 위치와 사격 위치를 하위 상태에 넘기고,
 * 엄폐 주기를 벗어날 때(이동 실패·공격 종료·표적 상실·사망) 엄폐 보류를 풀어 정리한다.
 */
USTRUCT(meta=(DisplayName="Use Selected Cover Pair", Category="AI Test"))
struct FPDAICoverCycleTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAICoverCycleData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDAICoverCycleTask() { bShouldCallTick = true; bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDAICoverPostureData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
	/** Bind to Use Selected Cover Pair.HidePosture for hiding; leave Standing before moving to fire. */
	UPROPERTY(EditAnywhere, Category="Parameter") EPDAICoverPosture Posture = EPDAICoverPosture::Standing;
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin="0.1", Units="s")) float TimeoutSeconds = 2.0f;
	float ElapsedSeconds = 0.0f;
};

/** Put in a separate state: success transitions to cover wait/reload or movement to fire. */
USTRUCT(meta=(DisplayName="Set Cover Posture", Category="AI Test"))
struct FPDAICoverPostureTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAICoverPostureData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};

USTRUCT()
struct FPDAICoverRunSpeedData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
	/** 엄폐 위치로 이동하는 동안의 최대 보행 속도다. */
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin="1.0", Units="cm/s")) float RunSpeed = 500.0f;
	TWeakObjectPtr<UCharacterMovementComponent> SavedMovement;
	float PreviousMaxWalkSpeed = 0.0f;
};

/** MoveToCover/ReturnToCover의 Move To 앞에 둔다. 상태를 나가면 원래 속도로 복구한다. */
USTRUCT(meta=(DisplayName="Run To Cover", Category="AI Test"))
struct FPDAICoverRunSpeedTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAICoverRunSpeedData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDAICoverRunSpeedTask() { bShouldCallTick = false; bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDAICoverFireData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
	/** 이 속도 이하로 줄어야 완전히 멈춘 것으로 보고 사격을 허용한다. */
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin="0.0", Units="cm/s")) float StoppedSpeed = 10.0f;
	bool bHoldReleased = false;
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin="0.1", Units="s")) float ReadyTimeoutSeconds = 2.0f;
	/** 준비 상태의 사선 검사 간격. 실제 연발 시작 직전 검사는 공격 능력이 별도로 수행한다. */
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin="0.02", Units="s")) float ReadyCheckIntervalSeconds = 0.1f;
	float ReadyCheckRemainingSeconds = 0.0f;
	bool bHasReadyCheck = false;
	bool bCachedCanFire = false;
	TWeakObjectPtr<AActor> ReadyCheckTarget;
	float ReadyWaitSeconds = 0.0f;
	FDelegateHandle BurstEndedHandle;
};

/**
 * 멈춘 뒤 엄폐 보류를 풀어 사격 능력의 일반 연발 한 번(1.5~3초)을 허용한다.
 * 연발 시간은 사격 능력이 정하고, 그 종료 알림을 받으면 성공한다. 나가면서 다시 사격을 보류한다.
 */
USTRUCT(meta=(DisplayName="Fire One Burst From Cover", Category="AI Test"))
struct FPDAICoverFireTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAICoverFireData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDAICoverFireTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDAIEmptyMagazineData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
};

/** 현재 든 무기의 탄창이 비었는지 확인한다. */
USTRUCT(meta=(DisplayName="Has Empty Magazine", Category="AI Test"))
struct FPDAIEmptyMagazineCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAIEmptyMagazineData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};

USTRUCT()
struct FPDAICoverReloadData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
};

/** 엄폐 보류를 유지한 채 공용 재장전을 요청하고 탄창이 채워질 때까지 기다린다. */
USTRUCT(meta=(DisplayName="Reload In Cover", Category="AI Test"))
struct FPDAICoverReloadTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAICoverReloadData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDAICoverReloadTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};

USTRUCT()
struct FPDAIClearNoiseData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemyController> Controller;
};

/** 조사 지점에서 잠시 살핀 뒤 소리 정보를 소비하고 순찰로 돌아갈 때 사용한다. */
USTRUCT(meta=(DisplayName="Clear Investigate Noise", Category="AI Test"))
struct FPDAIClearNoiseTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAIClearNoiseData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDAIClearNoiseTask() { bShouldCallTick = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** 같은 조사 위치의 반복 소리나 다른 판단 알림으로 살피기 시간을 초기화하지 않는다. */
USTRUCT(meta=(DisplayName="Has New Investigation Noise", Category="AI Test"))
struct FPDAINewInvestigationNoiseCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAIClearNoiseData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};

USTRUCT()
struct FPDAIClearLastSeenData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemyController> Controller;
};

/** 마지막 목격 위치 조사가 끝났을 때 사용한다. */
USTRUCT(meta=(DisplayName="Clear Last Seen Investigation", Category="AI Test"))
struct FPDAIClearLastSeenTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAIClearLastSeenData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDAIClearLastSeenTask() { bShouldCallTick = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDAISearchAroundClueData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemyController> Controller;
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
	bool bStarted = false;
};

/**
 * 단서(마지막 목격·소리) 접근을 마친 뒤의 살피기 상태(Wait(LastSeen), Wait(Investigating))에 추가한다.
 * 진입한 발밑을 중심으로 컨트롤러의 수색 반경 안 도달 가능한 지점을 수색 속도로 천천히 돌아다닌다.
 * 스스로 끝나지 않으며 상태 완료에 관여하지 않는다(수색 시간은 같은 상태의 기존 Delay가 정한다).
 * 상태를 나가면(시간 종료·새 단서·교전·사망) 자기 이동만 멈추고 속도를 되돌린다.
 */
USTRUCT(meta=(DisplayName="Search Around Clue", Category="AI Test"))
struct FPDAISearchAroundClueTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAISearchAroundClueData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDAISearchAroundClueTask()
	{
		bShouldStateChangeOnReselect = false;
#if WITH_EDITORONLY_DATA
		bConsideredForCompletion = false;
#endif
	}
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDAIHitCoverData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemyController> Controller;
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin="1.0", Units="cm")) float AcceptanceRadius = 10.0f;
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin="0.1", Units="s")) float SearchTimeoutSeconds = 2.0f;
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin="0.1", Units="s")) float MoveTimeoutSeconds = 10.0f;
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin="0.1", Units="s")) float PostureTimeoutSeconds = 2.0f;
	UPROPERTY(EditAnywhere, Category="Parameter", meta=(ClampMin="0.1", Units="s")) float GuardSeconds = 3.0f;
	FPDAICoverSelection Cover;
	EPDAIHitCoverPhase Phase = EPDAIHitCoverPhase::WaitingForSearch;
	float ElapsedSeconds = 0.0f;
	uint32 HitRevision = 0;
	bool bMovingToCover = true;
	bool bEvading = false;
	bool bStarted = false;
	bool bOwnsFocus = false;
	bool bRunSpeedApplied = false;
	float PreviousMaxWalkSpeed = 0.0f;
	bool bPreviousOrientRotationToMovement = false;
	bool bPreviousUseControllerDesiredRotation = false;
	TWeakObjectPtr<UCharacterMovementComponent> SavedMovement;
};

/** 피격 위치를 기준으로 방어·엄폐 접근·수색·경계한다. 발견한 플레이어와의 교전이 우선한다. */
USTRUCT(meta=(DisplayName="Take Cover After Unseen Hit", Category="AI Test"))
struct FPDAIHitCoverTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDAIHitCoverData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDAIHitCoverTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
private:
	static void ContinueApproach(FInstanceDataType& Data);
	static void BeginSearch(FInstanceDataType& Data);
	static void BeginAlert(FInstanceDataType& Data);
};
