// 포함 기능
// - 옥토 StateTree 상태 태스크(대기·추격·근접·돌진·도약·투척·변신·수색·귀환)와 전환 조건(Octo Has Target, Octo Selected Attack, Octo Transform Ready, 그리고 이전 순서 선택용 Octo Can Melee·Charge·Leap·Throw).
// - 각 태스크가 자기 상태의 시작 동작·판단·종료 정리를 맡는다. 컨트롤러는 감지·표적·이동 서비스만 제공한다.
// - 판단은 설정의 DecisionIntervalSeconds마다 한 번 한다. 현재 상태의 태스크만 판단하므로 감지 비용이 겹치지 않는다.
// - 완료 규칙(ST_Octo 전환 연결 기준):
//   Idle      : 끝나지 않는다(구역 안을 돌아다니며 대기 동작). 교전을 시작하면 표적이 생기고 Octo Has Target 조건으로 Chase로 간다.
//   Chase     : 표적을 잃으면 Succeeded → Search. 판단마다 표적을 갱신하고(유지시간·점수) 공격을 고른다(D10). Octo Selected Attack(공격 종류)으로 그 공격 상태로 간다.
//   Melee     : 공격을 마치면 Succeeded, 시작 실패면 Failed. 둘 다 → Chase. 시작한 공격은 끝까지 한다. 연계 예약이 있으면 연계 근접.
//   Charge    : 정상 종료 + 연계 대상 예약이면 Succeeded → Melee, 그 밖(벽·경계·정지·대상 없음)은 Failed → Chase.
//   Leap      : 공격을 마치면(착지·실패) Succeeded, 시작 실패면 Failed. 둘 다 → Chase. 연계 없음.
//   Throw     : 공격을 마치면 Succeeded, 시작 실패면 Failed. 둘 다 → Chase. 연계 없음. 날아가는 돌·꽂힌 돌은 공격이 끝나도 남는다.
//   Transform : 변신을 마치고 재개 대기가 끝나면 Succeeded, 시작 실패면 Failed. 둘 다 → Chase. 추격에서 Octo Transform Ready로 들어온다.
//   Search    : 수색 시간을 채우면 Succeeded → Return. 재발견·유효 피격이면 표적이 생겨 Octo Has Target으로 Chase.
//   Return    : 시작 위치에 도착해 귀환 초기화를 마치면 Succeeded → Idle. 재발견·유효 피격이면 Octo Has Target으로 Chase.
//   Failed    : 컨트롤러·옥토가 없을 때만 나온다.
// - 시험이 StateTree 실행 없이 같은 규칙을 돌릴 수 있도록 Begin/Step/End를 정적 함수로 둔다.
#pragma once

#include "CoreMinimal.h"
#include "PDOctoAttackTypes.h"
#include "StateTreeConditionBase.h"
#include "StateTreeTaskBase.h"
#include "PDOctoStateTreeTasks.generated.h"

class APDOctoAIController;

USTRUCT()
struct FPDOctoIdleTaskData
{
	GENERATED_BODY()
	float DecisionElapsed = 0.0f;
	/** 이 태스크의 판단 누적 시간. */
	float TaskTime = 0.0f;
	/** 대기 동작을 재생 중이면 끝나는 TaskTime. */
	float MotionEndTime = -1.0f;
	/** 이 시각 전에는 다음 지점을 찾지 않는다(지점 없음·이동 실패 뒤 재시도 대기). */
	float NextMoveTime = 0.0f;
	/** 돌아다니는 이동을 요청했고 아직 그 끝을 처리하지 않았다. */
	bool bMoving = false;
	/** 들어오기 전 보행 속도(나갈 때 되돌린다). 음수면 저장 안 함. */
	float SavedWalkSpeed = -1.0f;
};

/**
 * 교전 전 대기. 보스 구역 안을 느린 걸음으로 돌아다니고, 멈출 때마다 대기 동작 하나를 무작위로 끝까지 재생한 뒤 다음 지점으로 간다.
 * 구역 안 플레이어를 보거나 그 플레이어에게 피격되면 교전을 시작한다(돌아다니는 중에도).
 */
USTRUCT(meta=(DisplayName="Octo Idle", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoIdleTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoIdleTaskData;
	FPDOctoIdleTask() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;

	static void Begin(APDOctoAIController& Controller, FInstanceDataType& Data);
	static EStateTreeRunStatus Step(APDOctoAIController& Controller, FInstanceDataType& Data, float StepSeconds);
	static void End(APDOctoAIController& Controller, FInstanceDataType& Data);
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct FPDOctoChaseTaskData
{
	GENERATED_BODY()
	float DecisionElapsed = 0.0f;
	/** 이 태스크의 판단 누적 시간. 재요청 대기에 쓴다. */
	float TaskTime = 0.0f;
	/** 이 시각 전에는 실패한 추격 이동을 다시 요청하지 않는다. */
	float NextMoveTime = 0.0f;
	/** 추격 이동을 요청했고 아직 그 종료를 처리하지 않았다. */
	bool bMoveRequested = false;
};

/**
 * 추격. 보이는 표적을 정지 거리(표면 기준)까지 쫓고, 안이면 멈춰 주시한다. 근접 조건이 맞으면 ST가 Melee로 보낸다.
 * 표적이 무효(기절·구역 이탈 등)이거나 가려지면 보이는 다른 유효 플레이어로 바꾸고, 없으면 마지막 목격 위치를 남기고 끝난다.
 */
USTRUCT(meta=(DisplayName="Octo Chase", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoChaseTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoChaseTaskData;
	FPDOctoChaseTask() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;

	static void Begin(APDOctoAIController& Controller, FInstanceDataType& Data);
	static EStateTreeRunStatus Step(APDOctoAIController& Controller, FInstanceDataType& Data, float StepSeconds);
};

USTRUCT()
struct FPDOctoSearchTaskData
{
	GENERATED_BODY()
	float DecisionElapsed = 0.0f;
	/** 접근을 마친 뒤 흐른 수색 시간. 주변 이동 상태와 관계없이 흐른다. */
	float SearchElapsed = 0.0f;
	/** 마지막 목격 위치 접근을 마치고 주변 이동을 시작했다. */
	bool bApproachDone = false;
};

/**
 * 수색. 마지막 목격 위치로 간 뒤(이동이 끝나면 그 자리에서) 주변을 살피며 수색 시간을 센다.
 * 보이는 유효 플레이어나 유효 피격이 있으면 그 플레이어를 표적으로 정한다(보이지 않는 플레이어 위치는 읽지 않는다).
 */
USTRUCT(meta=(DisplayName="Octo Search", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoSearchTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoSearchTaskData;
	FPDOctoSearchTask() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

	static void Begin(APDOctoAIController& Controller, FInstanceDataType& Data);
	static EStateTreeRunStatus Step(APDOctoAIController& Controller, FInstanceDataType& Data, float StepSeconds);
	static void End(APDOctoAIController& Controller);
};

USTRUCT()
struct FPDOctoReturnTaskData
{
	GENERATED_BODY()
	float DecisionElapsed = 0.0f;
	float TaskTime = 0.0f;
	float NextMoveTime = 0.0f;
	bool bMoveRequested = false;
};

/**
 * 귀환. 표적·마지막 목격 위치를 지우고 귀환 단계로 바꾼 뒤 시작 위치로 간다. 이동이 닿지 못하면 잠시 뒤 다시 요청한다.
 * 같은 판단에서 재발견·유효 피격이 도착보다 먼저다. 도착하면 기반의 귀환 초기화(HP 회복·피해 참여 초기화·대기 단계)를 한다.
 */
USTRUCT(meta=(DisplayName="Octo Return", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoReturnTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoReturnTaskData;
	FPDOctoReturnTask() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;

	static void Begin(APDOctoAIController& Controller, FInstanceDataType& Data);
	static EStateTreeRunStatus Step(APDOctoAIController& Controller, FInstanceDataType& Data, float StepSeconds);
};

/** StateTree 컴파일러는 모든 노드에 인스턴스 데이터를 요구한다. 조건·근접 태스크는 저장할 값이 없다. */
USTRUCT()
struct FPDOctoConditionData
{
	GENERATED_BODY()
};

/**
 * 근접(전조 → 고정 → 1타 → 2타 → 마무리 → 회복). 시작·완료 확인·이탈 시 정리만 한다.
 * 진행·판정·타이머는 옥토의 공격 컴포넌트 한 곳이 맡는다(같은 시간을 태스크가 다시 세지 않는다).
 * 완료: 모든 타격·회복을 마치면 Succeeded, 시작 실패면 Failed. ST_Octo는 둘 다 Chase로 보낸다.
 */
USTRUCT(meta=(DisplayName="Octo Melee", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoMeleeTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	FPDOctoMeleeTask() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

	static bool Begin(APDOctoAIController& Controller);
	static EStateTreeRunStatus Step(const APDOctoAIController& Controller);
	static void End(const APDOctoAIController& Controller);
};

/**
 * 돌진(전조 → 고정 → 구르기 → 끝난 방식별 회복). 시작·완료 확인·이탈 시 정리만 한다.
 * 완료: 정상 종료이고 연계 대상(종료 지점 근접 거리·정면 각도)이 예약되면 Succeeded → Melee(연계 근접),
 * 벽·경계·정지 종료나 연계 대상 없음·시작 실패면 Failed → Chase.
 */
USTRUCT(meta=(DisplayName="Octo Charge", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoChargeTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	FPDOctoChargeTask() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

	static bool Begin(APDOctoAIController& Controller);
	static EStateTreeRunStatus Step(const APDOctoAIController& Controller);
};

/**
 * 도약(전조·착지점 추적 → 고정 → 포물선 비행 → 착지 범위 피해·넉백 또는 실패 낙하 → 회복). 시작·완료 확인·이탈 시 정리만 한다.
 * 완료: 공격을 마치면(착지·실패 모두) Succeeded, 시작 실패면 Failed. 둘 다 → Chase. 착지 뒤 연계는 없다.
 */
USTRUCT(meta=(DisplayName="Octo Leap", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoLeapTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	FPDOctoLeapTask() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

	static bool Begin(APDOctoAIController& Controller);
	static EStateTreeRunStatus Step(const APDOctoAIController& Controller);
};

/**
 * 현재 표적에게 도약을 시작할 수 있다(도약 거리 구간 또는 돌진 경로가 막힌 돌진 구간·재사용 대기·착지점).
 * 이전 순서 선택용 전환 조건(지금 ST_Octo는 Octo Selected Attack을 쓴다).
 */
USTRUCT(meta=(DisplayName="Octo Can Leap", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoCanLeapCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	static bool Test(const APDOctoAIController& Controller);
};

/**
 * 돌 투척(내려찍기 → 돌 솟음 → 돌마다 집기·조준·던짐 → 회복). 시작·완료 확인·이탈 시 정리(남은 돌 포함)만 한다.
 * 완료: 공격을 마치면 Succeeded, 시작 실패면 Failed. 둘 다 → Chase.
 */
USTRUCT(meta=(DisplayName="Octo Throw", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoThrowTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	FPDOctoThrowTask() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

	static bool Begin(APDOctoAIController& Controller);
	static EStateTreeRunStatus Step(const APDOctoAIController& Controller);
};

/** 현재 표적에게 돌 투척을 시작할 수 있다(투척 거리 구간·재사용 대기·포물선 궤적·돌 개수). 이전 순서 선택용 전환 조건(지금 ST_Octo는 Octo Selected Attack을 쓴다). */
USTRUCT(meta=(DisplayName="Octo Can Throw", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoCanThrowCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	static bool Test(const APDOctoAIController& Controller);
};

/** 현재 표적에게 돌진을 시작할 수 있다(돌진 거리 구간·재사용 대기·직선 경로). 이전 순서 선택용 전환 조건(지금 ST_Octo는 Octo Selected Attack을 쓴다). */
USTRUCT(meta=(DisplayName="Octo Can Charge", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoCanChargeCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	static bool Test(const APDOctoAIController& Controller);
};

/** 현재 표적에게 근접을 시작할 수 있다(시작 거리·세로 겹침·재사용 대기). 이전 순서 선택용 전환 조건(지금 ST_Octo는 Octo Selected Attack을 쓴다). 값만 읽는다. */
USTRUCT(meta=(DisplayName="Octo Can Melee", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoCanMeleeCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	static bool Test(const APDOctoAIController& Controller);
};

/**
 * 2페이즈 변신(D11~D14). 시작에서 남은 돌을 정리하고 변신(무적·성장·동작)을 시작한다. 진행·무적·크기는 페이즈 컴포넌트가 맡는다.
 * 완료: 변신 시간이 끝나 2페이즈가 되고 재개 대기(TransformResumeSeconds)가 끝나면 Succeeded → Chase. 시작 실패면 Failed → Chase.
 * 변신 중에 상태를 떠나면 2페이즈 크기로 바로 끝내고 무적을 푼다.
 */
USTRUCT(meta=(DisplayName="Octo Transform", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoTransformTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	FPDOctoTransformTask() { bShouldStateChangeOnReselect = false; }
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

	static bool Begin(APDOctoAIController& Controller);
	static EStateTreeRunStatus Step(const APDOctoAIController& Controller);
	static void End(const APDOctoAIController& Controller);
};

/**
 * HP 임계로 변신이 예약됐고 지금 공격 중이 아니다(현재 공격은 끝까지 한 뒤). 값만 읽는다. 추격 → 변신 전환에 쓴다.
 * 예약 중에는 패턴 선택이 공격을 고르지 않으므로 공격 전환과 겹치지 않는다. 수색 중 재발견도 추격을 거쳐 변신이 먼저다.
 */
USTRUCT(meta=(DisplayName="Octo Transform Ready", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoTransformReadyCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	static bool Test(const APDOctoAIController& Controller);
};

/**
 * 추격이 고른 공격(패턴 선택, D10)이 AttackType이다. 값만 읽는다. 추격 → 근접·돌진·도약·투척 전환에 쓴다(공격마다 하나씩).
 * 선택은 추격 태스크가 판단마다 한다: 공격 사이 휴식 뒤, 근접 가능하면 근접, 아니면 시작 가능한 돌진·도약·투척 중 가중치 무작위(직전 패턴 제외).
 */
USTRUCT(meta=(DisplayName="Octo Selected Attack", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoSelectedAttackCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	static bool Test(const APDOctoAIController& Controller, EPDOctoAttackType AttackType);

	/** 이 전환이 받는 공격. */
	UPROPERTY(EditAnywhere, Category="Parameter")
	EPDOctoAttackType AttackType = EPDOctoAttackType::Melee;
};

/** 옥토에 유효한 현재 표적이 있다. 값만 읽는다. 대기·수색·귀환 → 추격 전환에 쓴다. */
USTRUCT(meta=(DisplayName="Octo Has Target", Category="PADO|Boss|Octo"))
struct PADO_API FPDOctoHasTargetCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDOctoConditionData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};
