#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "StateTreeConditionBase.h"
#include "PDDroneController.h"
#include "PDDroneStateTreeTasks.generated.h"

/** StateTree 컴파일러는 모든 노드에 인스턴스 데이터를 요구한다. 상태별 태스크와 전환 조건은 저장할 값이 없다. */
USTRUCT()
struct FPDDroneStateTaskData
{
	GENERATED_BODY()
};

/**
 * 상태별 태스크 공통. 진입 시 그 상태의 시작 동작을 하고, 상태가 이어지는 동안 감지·판단을 갱신한다.
 * 다음 상태는 정하지 않는다. 전환은 Drone Transition Signal 조건으로 StateTree가 고른다.
 * 컨텍스트 오너(드론 AIController)를 직접 쓰므로 바인딩이 필요 없다. 잎 상태마다 하나씩만 둔다.
 */
USTRUCT(meta=(Hidden))
struct FPDDroneStateTaskBase : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDDroneStateTaskData;
	FPDDroneStateTaskBase() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
protected:
	virtual EPDDroneBehavior GetDroneState() const { return EPDDroneBehavior::Patrol; }
};

/** 순찰. 경로 점 또는 시작 위치 주변을 날며, 발견·피격 시 교전, 소음 시 수색을 요청한다. */
USTRUCT(meta=(DisplayName="Drone Patrol", Category="PADO|AI|Drone"))
struct FPDDronePatrolTask : public FPDDroneStateTaskBase
{
	GENERATED_BODY()
protected:
	virtual EPDDroneBehavior GetDroneState() const override { return EPDDroneBehavior::Patrol; }
};

/** 교전. 무기를 펼치고 표적 주위를 날며 사격한다. 표적을 잃으면 표적 상실 신호를 낸다. */
USTRUCT(meta=(DisplayName="Drone Combat", Category="PADO|AI|Drone"))
struct FPDDroneCombatTask : public FPDDroneStateTaskBase
{
	GENERATED_BODY()
protected:
	virtual EPDDroneBehavior GetDroneState() const override { return EPDDroneBehavior::Combat; }
};

/** 수색. 마지막 목격(또는 소음) 위치로 간 뒤 주변을 살피고, 시간이 끝나면 수색 완료 신호를 낸다. */
USTRUCT(meta=(DisplayName="Drone Search", Category="PADO|AI|Drone"))
struct FPDDroneSearchTask : public FPDDroneStateTaskBase
{
	GENERATED_BODY()
protected:
	virtual EPDDroneBehavior GetDroneState() const override { return EPDDroneBehavior::Search; }
};

/** 전환 조건이 읽을 신호. 전환마다 다른 값을 넣는다. */
USTRUCT()
struct FPDDroneTransitionConditionData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Parameter")
	EPDDroneTransitionSignal Signal = EPDDroneTransitionSignal::CombatRequested;
};

/** 드론 전환 신호를 읽는다. 값만 읽고 아무것도 바꾸지 않는다. */
USTRUCT(meta=(DisplayName="Drone Transition Signal", Category="PADO|AI|Drone"))
struct FPDDroneTransitionCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDDroneTransitionConditionData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};
