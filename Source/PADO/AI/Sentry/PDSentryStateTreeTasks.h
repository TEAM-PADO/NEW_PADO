#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "StateTreeConditionBase.h"
#include "PDSentryController.h"
#include "PDSentryStateTreeTasks.generated.h"

/** StateTree 컴파일러는 모든 노드에 인스턴스 데이터를 요구한다. 상태별 태스크와 전환 조건은 저장할 값이 없다. */
USTRUCT()
struct FPDSentryStateTaskData
{
	GENERATED_BODY()
};

/**
 * 상태별 태스크 공통. 진입 시 그 상태의 시작 동작을 하고, 상태가 이어지는 동안 감지·판단을 갱신한다.
 * 다음 상태는 정하지 않는다. 전환은 Sentry Transition Signal 조건으로 StateTree가 고른다.
 * 컨텍스트 오너(센트리 AIController)를 직접 쓰므로 바인딩이 필요 없다. 잎 상태마다 하나씩만 둔다.
 */
USTRUCT(meta=(Hidden))
struct FPDSentryStateTaskBase : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDSentryStateTaskData;
	FPDSentryStateTaskBase() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
protected:
	virtual EPDSentryBehavior GetSentryState() const { return EPDSentryBehavior::Idle; }
};

/** 경계 훑기. 포탑을 좌우로 천천히 돌리며, 발견·피격 시 교전, 소음 시 경계를 요청한다. */
USTRUCT(meta=(DisplayName="Sentry Idle", Category="PADO|AI|Sentry"))
struct FPDSentryIdleTask : public FPDSentryStateTaskBase
{
	GENERATED_BODY()
protected:
	virtual EPDSentryBehavior GetSentryState() const override { return EPDSentryBehavior::Idle; }
};

/** 교전. 포탑으로 표적을 겨누고 사격한다. 표적을 잃으면 표적 상실 신호를 낸다. */
USTRUCT(meta=(DisplayName="Sentry Combat", Category="PADO|AI|Sentry"))
struct FPDSentryCombatTask : public FPDSentryStateTaskBase
{
	GENERATED_BODY()
protected:
	virtual EPDSentryBehavior GetSentryState() const override { return EPDSentryBehavior::Combat; }
};

/** 경계. 마지막 목격(또는 소음) 위치 쪽을 살피고, 시간이 끝나면 경계 종료 신호를 낸다. */
USTRUCT(meta=(DisplayName="Sentry Alert", Category="PADO|AI|Sentry"))
struct FPDSentryAlertTask : public FPDSentryStateTaskBase
{
	GENERATED_BODY()
protected:
	virtual EPDSentryBehavior GetSentryState() const override { return EPDSentryBehavior::Alert; }
};

/** 전환 조건이 읽을 신호. 전환마다 다른 값을 넣는다. */
USTRUCT()
struct FPDSentryTransitionConditionData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category="Parameter")
	EPDSentryTransitionSignal Signal = EPDSentryTransitionSignal::CombatRequested;
};

/** 센트리 전환 신호를 읽는다. 값만 읽고 아무것도 바꾸지 않는다. */
USTRUCT(meta=(DisplayName="Sentry Transition Signal", Category="PADO|AI|Sentry"))
struct FPDSentryTransitionCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDSentryTransitionConditionData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};
