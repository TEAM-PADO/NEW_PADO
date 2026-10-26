// 포함 기능
// - Controller의 표적·시야·기억·복귀 조건·교전 단계를 StateTree에 전달
// - 보이는 표적 추격과 마지막 목격 위치 수색, 이동 실패 시 재시도 대기
// - 중앙 복귀, 복귀 중 전투 재개, 도착 후에만 전투 초기화
// - 보스에 공격을 요청하고 실행 완료 후 회복 시간까지 대기
#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "AITypes.h"
#include "PADO/AI/Boss/PDBossCharacterBase.h"
#include "PDBigOneStateTreeTasks.generated.h"

class APDBigOneAIController;

USTRUCT()
struct FPDBigOneObserveData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDBigOneAIController> Controller;
	UPROPERTY(EditAnywhere, Category="Output") EPDBossEncounterPhase Phase = EPDBossEncounterPhase::Dormant;
	UPROPERTY(EditAnywhere, Category="Output") bool bHasTarget = false;
	UPROPERTY(EditAnywhere, Category="Output") bool bTargetVisible = false;
	UPROPERTY(EditAnywhere, Category="Output") bool bHasRecentLastSeen = false;
	UPROPERTY(EditAnywhere, Category="Output") FVector LastSeenLocation = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, Category="Output") bool bShouldReturnHome = false;
	UPROPERTY(EditAnywhere, Category="Output") bool bCanAttack = false;
	UPROPERTY(EditAnywhere) FStateTreeDelegateDispatcher OnDecisionChanged;
	FDelegateHandle ListenerHandle;
};

/** Root에서 실행을 유지한다. 판단 정보가 바뀌면 OnDecisionChanged를 발신한다. */
USTRUCT(meta=(DisplayName="BigOne Observe Decision", Category="PADO|Boss"))
struct FPDBigOneObserveTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDBigOneObserveData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDBigOneObserveTask() { bShouldCallTick = false; bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	static void CopyDecision(FInstanceDataType& Data);
};

USTRUCT()
struct FPDBigOneApproachData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDBigOneAIController> Controller;
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="1.0")) float ApproachAcceptanceRadius = 300.0f;
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="1.0")) float SearchAcceptanceRadius = 150.0f;
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0.0")) float MoveRetrySeconds = 2.0f;
	TWeakObjectPtr<AActor> MovingTarget;
	FVector SearchGoal = FVector::ZeroVector;
	FAIRequestID MoveRequestID;
	float NextMoveRequestTime = 0.0f;
};

/** 표적이 보이면 접근하고, 숨었으면 마지막 목격 위치로 수색한다. 둘 다 없으면 성공으로 끝난다. */
USTRUCT(meta=(DisplayName="BigOne Approach Or Search", Category="PADO|Boss"))
struct FPDBigOneApproachTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDBigOneApproachData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDBigOneApproachTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDBigOneReturnData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDBigOneAIController> Controller;
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0.0")) float MoveRetrySeconds = 2.0f;
	FAIRequestID MoveRequestID;
	float NextMoveRequestTime = 0.0f;
	bool bArrived = false;
};

/**
 * 중앙으로 복귀한다. 결과로 다음 상태를 구분한다.
 * Succeeded: 중앙 도착 후 전투 초기화 완료(잠듦). Failed: 구역 재진입·피격으로 교전 재개 또는 실행 불가.
 * Observe의 Phase 출력은 Controller 갱신 주기만큼 늦으므로 완료 전환에 사용하지 않는다.
 */
USTRUCT(meta=(DisplayName="BigOne Return Home", Category="PADO|Boss"))
struct FPDBigOneReturnTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDBigOneReturnData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDBigOneReturnTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDBigOneAttackData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDBigOneAIController> Controller;
	bool bRecovering = false;
	float RecoveryEndTime = 0.0f;
};

/**
 * 보스에 공격을 요청하고 예고·실행이 끝날 때까지 기다린 뒤, 보스가 알려준 회복 시간만큼 더 기다린다.
 * 시작하지 못하면 Failed, 회복까지 끝나면 Succeeded. 상태를 벗어나도 이미 결정한 공격을 취소하지 않는다.
 */
USTRUCT(meta=(DisplayName="BigOne Attack", Category="PADO|Boss"))
struct FPDBigOneAttackTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDBigOneAttackData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	FPDBigOneAttackTask() { bShouldStateChangeOnReselect = false; }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
