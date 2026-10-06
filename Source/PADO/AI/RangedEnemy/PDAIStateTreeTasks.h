#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "StateTreeConditionBase.h"
#include "PDAIStateTreeTasks.generated.h"

class APDRangedEnemyController;
class APDRangedEnemy;

USTRUCT()
struct FPDAIObserveData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemyController> Controller;
	UPROPERTY(EditAnywhere, Category="Output") bool bHasVisibleTarget = false;
	UPROPERTY(EditAnywhere, Category="Output") bool bHasNoise = false;
	UPROPERTY(EditAnywhere, Category="Output") FVector NoiseLocation = FVector::ZeroVector;
	UPROPERTY(EditAnywhere) FStateTreeDelegateDispatcher OnDecisionChanged;
	FDelegateHandle ListenerHandle;
};

/** [기존 뼈대 참고] 이벤트를 StateTree로 전달하되 표적 Actor는 Controller 한 곳에서 관리한다. */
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
struct FPDAIAttackData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemyController> Controller;
	UPROPERTY(EditAnywhere, Category="Context") TObjectPtr<APDRangedEnemy> Enemy;
};

/** [재설계] StateTree는 공격 Ability를 시작하고 상태 종료 시 취소한다. */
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
