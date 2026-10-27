#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "StateTreeConditionBase.h"
#include "PDAIStateTreeTasks.generated.h"

class APDRangedEnemyController;
class APDRangedEnemy;
class USplineComponent;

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
