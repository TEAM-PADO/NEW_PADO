// 포함 기능
// - Root의 판단 관찰: Controller 판단 정보를 출력으로 복사하고 바뀌면 OnDecisionChanged 발신(하위 상태는 Bool Compare 조건으로 진입)
// - 대기·배회, 소리 조사, 추적, 근접 공격, 마지막 목격 위치 수색, 원래 자리 복귀
// - 이동 요청 ID로 결과를 연결하고, 경로 이동 실패 시 재시도 대기
#pragma once

#include "CoreMinimal.h"
#include "AITypes.h"
#include "StateTreeTaskBase.h"
#include "StateTreeDelegate.h"
#include "PDZombieStateTreeTasks.generated.h"

class APDZombieController;

USTRUCT()
struct FPDZombieObserveData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDZombieController> Controller;
	UPROPERTY(EditAnywhere, Category="Output") bool bCanAttack = false;
	UPROPERTY(EditAnywhere, Category="Output") bool bTargetVisible = false;
	UPROPERTY(EditAnywhere, Category="Output") bool bHasNoise = false;
	UPROPERTY(EditAnywhere, Category="Output") FVector NoiseLocation = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Category="Output") bool bHasLastSeen = false;
	UPROPERTY(EditAnywhere, Category="Output") FVector LastSeenLocation = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Category="Output") bool bShouldReturnHome = false;
	UPROPERTY(EditAnywhere) FStateTreeDelegateDispatcher OnDecisionChanged;
	FDelegateHandle ListenerHandle;
};

/** Root에서 실행을 유지한다. 판단 정보가 바뀌면 OnDecisionChanged를 발신한다. */
USTRUCT(meta=(DisplayName="Zombie Observe Decision", Category="PADO|Zombie"))
struct FPDZombieObserveTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDZombieObserveData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDZombieObserveTask() { bShouldCallTick = false; bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	static void CopyDecision(FInstanceDataType& Data);
};

/** 이동하는 태스크가 공유하는 요청 상태. */
USTRUCT()
struct FPDZombieMoveData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDZombieController> Controller;
	FAIRequestID MoveRequestID;
	float NextMoveRequestTime = 0.0f;
	/** 추적 중 포위 자리로 다시 요청할 시각. */
	float NextApproachTime = 0.0f;
	int32 ConsecutiveMoveFailures = 0;
	FVector Goal = FVector::ZeroVector;
	bool bHasGoal = false;
	TWeakObjectPtr<AActor> GoalActor;
	/** 대기·살피기·수색이 끝나는 시각. */
	float PhaseEndTime = 0.0f;
	bool bWaiting = false;
	bool bSearching = false;
};

/**
 * 근접 공격 태스크 데이터. 준비 동작 중 표적을 따라 걷는 이동 요청 상태를 함께 둔다.
 * ST_Zombie에 저장된 인스턴스 데이터 타입 이름이라 이름은 유지한다(Controller 속성도 상속으로 그대로).
 */
USTRUCT()
struct FPDZombieControllerData : public FPDZombieMoveData
{
	GENERATED_BODY()
};

USTRUCT()
struct FPDZombieIdleData : public FPDZombieMoveData
{
	GENERATED_BODY()
	/** 배회 출발 전 제자리에서 돌아서는 중. 다 돌면 걷기 시작한다. */
	bool bTurning = false;
	FVector TurnDirection = FVector::ForwardVector;
	/** 원래 자리에서 짧게 배회하는 반경. 0이면 제자리에 서 있는다. 좀비의 이탈 거리보다 작게 둔다. */
	UPROPERTY(EditAnywhere, Category="Wander", meta=(ClampMin="0.0", Units="cm")) float WanderRadius = 300.0f;
	UPROPERTY(EditAnywhere, Category="Wander", meta=(ClampMin="0.0", Units="s")) float MinWanderWaitSeconds = 3.0f;
	UPROPERTY(EditAnywhere, Category="Wander", meta=(ClampMin="0.0", Units="s")) float MaxWanderWaitSeconds = 6.0f;
	UPROPERTY(EditAnywhere, Category="Wander", meta=(ClampMin="10.0", Units="cm")) float AcceptanceRadius = 100.0f;
};

/** 원래 자리 주변을 짧게 배회하고 쉰다. 걷기 전에 갈 방향으로 먼저 돌아선다(옆·뒤로 미끄러지며 출발하지 않게). 끝나지 않는다. */
USTRUCT(meta=(DisplayName="Zombie Idle Wander", Category="PADO|Zombie"))
struct FPDZombieIdleTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDZombieIdleData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDZombieIdleTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDZombieInvestigateData : public FPDZombieMoveData
{
	GENERATED_BODY()
	FVector NoiseGoal = FVector::ZeroVector;
	bool bHasNoiseGoal = false;
	FVector SweepOrigin = FVector::ZeroVector;
	float CurrentSweepRadius = 0.0f;
	/** 소리 위치에 도착한 뒤 주변을 돌아보는 시간(총성 기준). 폭발처럼 큰 소리는 LoudNoiseScale배. */
	UPROPERTY(EditAnywhere, Category="Investigate", meta=(ClampMin="0.0", Units="s")) float LookSeconds = 4.0f;
	/** 도착 후 돌아볼 무작위 지점 반경(총성 기준). */
	UPROPERTY(EditAnywhere, Category="Investigate", meta=(ClampMin="0.0", Units="cm")) float SweepRadius = 400.0f;
	/** 폭발처럼 큰 소리일 때 돌아보는 시간·반경 배율. */
	UPROPERTY(EditAnywhere, Category="Investigate", meta=(ClampMin="1.0")) float LoudNoiseScale = 1.5f;
	UPROPERTY(EditAnywhere, Category="Investigate", meta=(ClampMin="10.0", Units="cm")) float AcceptanceRadius = 150.0f;
};

/**
 * 들은 소리 위치로 이동한 뒤 주변 무작위 지점을 수색 속도로 잠시 돌아보고 단서를 지운다.
 * 폭발처럼 큰 소리는 더 넓게·오래 돌아본다. 새 소리가 들리면 목적지를 바꾼다.
 */
USTRUCT(meta=(DisplayName="Zombie Investigate Noise", Category="PADO|Zombie"))
struct FPDZombieInvestigateTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDZombieInvestigateData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDZombieInvestigateTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** 보이는 표적에게 이동 가능한 경로로 접근한다. 표적이 없어지면 성공으로 끝난다. */
USTRUCT(meta=(DisplayName="Zombie Chase Target", Category="PADO|Zombie"))
struct FPDZombieChaseTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDZombieMoveData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDZombieChaseTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/**
 * 좀비에 근접 공격을 요청하고 준비·타격·후딜이 끝날 때까지 기다린다.
 * 준비 동작 동안은 멈추지 않고 표적을 따라 걷고(좀비의 공격 이동 속도), 후딜에는 멈춘다.
 * 시작하지 못하면 Failed. 상태를 벗어나도 이미 시작한 공격은 취소하지 않는다.
 */
USTRUCT(meta=(DisplayName="Zombie Melee Attack", Category="PADO|Zombie"))
struct FPDZombieAttackTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDZombieControllerData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDZombieAttackTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDZombieSearchData : public FPDZombieMoveData
{
	GENERATED_BODY()
	FVector ClueLocation = FVector::ZeroVector;
	FVector SweepOrigin = FVector::ZeroVector;
	float NextClueUpdateTime = 0.0f;
	bool bHasApproachGoal = false;
	bool bTriedFallbackGoal = false;
	/** 마지막 목격 위치 도착 후 주변을 수색하는 시간. 끝나면 복귀한다. */
	UPROPERTY(EditAnywhere, Category="Search", meta=(ClampMin="0.0", Units="s")) float SearchSeconds = 4.0f;
	UPROPERTY(EditAnywhere, Category="Search", meta=(ClampMin="0.0", Units="cm")) float SearchRadius = 600.0f;
	/** 수색 지점 도착 거리. 마지막 목격 위치는 1.2배로 본다. */
	UPROPERTY(EditAnywhere, Category="Search", meta=(ClampMin="10.0", Units="cm")) float AcceptanceRadius = 100.0f;
};

/** 마지막 목격 위치로 간 뒤 주변 무작위 지점을 정해진 시간 동안 수색하고 단서를 지운다. */
USTRUCT(meta=(DisplayName="Zombie Search Last Seen", Category="PADO|Zombie"))
struct FPDZombieSearchTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDZombieSearchData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDZombieSearchTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** 원래 자리로 돌아간다. 길이 막히면 잠시 기다렸다 다시 시도한다. */
USTRUCT(meta=(DisplayName="Zombie Return Home", Category="PADO|Zombie"))
struct FPDZombieReturnTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDZombieMoveData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDZombieReturnTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
