#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "StateTreeConditionBase.h"
#include "PDHunterAIController.h"
#include "PDHunterStateTreeTask.generated.h"

/** StateTree 컴파일러는 모든 노드에 인스턴스 데이터를 요구한다. 상태별 태스크와 전환 조건은 저장할 값이 없다. */
USTRUCT()
struct FPDHunterStateTaskData
{
	GENERATED_BODY()
};

/**
 * 상태별 태스크 공통. 진입 시 그 상태의 시작 동작을 실행하고, 상태가 이어지는 동안 감지·행동·공격을 갱신한다.
 * 다음 상태는 정하지 않는다. 전환은 Hunter Transition Signal 조건으로 StateTree가 고른다.
 * 컨텍스트 오너(사냥꾼 AIController)를 직접 쓰므로 바인딩이 필요 없다. 잎 상태마다 하나씩만 둔다.
 */
USTRUCT(meta=(Hidden))
struct FPDHunterStateTaskBase : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDHunterStateTaskData;
	FPDHunterStateTaskBase() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
protected:
	virtual EPDHunterBehavior GetHunterState() const { return EPDHunterBehavior::Idle; }
};

/** 시작 위치 대기. 공원 안 발견·유효 피격을 감시한다. 귀환에서 들어오면 귀환을 마무리한다(체력 유지, 피해 참여 정리). */
USTRUCT(meta=(DisplayName="Hunter Idle", Category="PADO|Boss|Hunter"))
struct FPDHunterIdleTask : public FPDHunterStateTaskBase
{
	GENERATED_BODY()
protected:
	virtual EPDHunterBehavior GetHunterState() const override { return EPDHunterBehavior::Idle; }
};

/** 교전. 대기·귀환에서 들어오면 교전 단계로 바꾸고 표적을 정한다. 사거리 밖 추격·사거리 안 정지·공격·후딜 재배치를 한다. */
USTRUCT(meta=(DisplayName="Hunter Combat", Category="PADO|Boss|Hunter"))
struct FPDHunterCombatTask : public FPDHunterStateTaskBase
{
	GENERATED_BODY()
protected:
	virtual EPDHunterBehavior GetHunterState() const override { return EPDHunterBehavior::Chase; }
};

/** 수색. 들어오면 마지막 목격 위치로 이동하고, 도착(또는 이동 종료) 후 수색 시간을 센다. */
USTRUCT(meta=(DisplayName="Hunter Search", Category="PADO|Boss|Hunter"))
struct FPDHunterSearchTask : public FPDHunterStateTaskBase
{
	GENERATED_BODY()
protected:
	virtual EPDHunterBehavior GetHunterState() const override { return EPDHunterBehavior::Search; }
};

/** 귀환. 들어오면 표적·마지막 목격 위치를 지우고 귀환 단계로 바꾼 뒤 시작 위치로 이동한다. 실패·중단 시 재요청한다. */
USTRUCT(meta=(DisplayName="Hunter Return", Category="PADO|Boss|Hunter"))
struct FPDHunterReturnTask : public FPDHunterStateTaskBase
{
	GENERATED_BODY()
protected:
	virtual EPDHunterBehavior GetHunterState() const override { return EPDHunterBehavior::Return; }
};

/** 사냥꾼 전환 신호를 읽는다. 값만 읽고 아무것도 바꾸지 않는다. */
USTRUCT(meta=(DisplayName="Hunter Transition Signal", Category="PADO|Boss|Hunter"))
struct FPDHunterTransitionCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDHunterStateTaskData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	UPROPERTY(EditAnywhere, Category="Condition")
	EPDHunterTransitionSignal Signal = EPDHunterTransitionSignal::CombatRequested;
};
