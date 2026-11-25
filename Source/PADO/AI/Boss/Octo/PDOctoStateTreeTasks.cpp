#include "PDOctoStateTreeTasks.h"

#include "PDOcto.h"
#include "PDOctoAIController.h"
#include "PDOctoAttackComponent.h"
#include "PDOctoConfigData.h"
#include "PDOctoPhaseComponent.h"
#include "PADO/AI/Components/PDAISearchSweepComponent.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "StateTreeExecutionContext.h"

namespace PDOctoStateTree
{
	/** 컨텍스트 오너가 판단할 수 있는 옥토 컨트롤러면 돌려준다. 정지 판단(사망·레이드 종료)도 여기서 한다. */
	APDOctoAIController* GetActiveController(FStateTreeExecutionContext& Context)
	{
		APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner());
		return IsValid(Controller) && Controller->CanAct() ? Controller : nullptr;
	}

	/** 판단 간격이 찼으면 누적 시간을 판단 한 번의 경과로 돌려준다. */
	bool ConsumeDecision(float& Elapsed, const float DeltaTime, const float Interval, float& OutStep)
	{
		Elapsed += DeltaTime;
		if (Elapsed < Interval) return false;
		OutStep = Elapsed;
		Elapsed = 0.0f;
		return true;
	}

	/**
	 * 끝난 이동을 재요청 대기로 바꾸고, 대기가 지났으면 다시 요청한다(추격·귀환 공용).
	 * 도착으로 끝난 이동은 대기 없이 다음 요청을 허용한다.
	 */
	void UpdateRetryMove(APDOctoAIController& Controller, float& TaskTime, float& NextMoveTime, bool& bMoveRequested,
		const float StepSeconds, const float RetrySeconds, const TFunctionRef<void()> RequestMove)
	{
		TaskTime += StepSeconds;
		if (!Controller.IsMoveEnded()) return;
		if (bMoveRequested)
		{
			bMoveRequested = false;
			if (!Controller.DidMoveReachGoal()) NextMoveTime = TaskTime + RetrySeconds;
		}
		if (TaskTime < NextMoveTime) return;
		RequestMove();
		bMoveRequested = true;
		// 요청 즉시 실패했으면 다음 판단부터 대기한다.
		if (Controller.IsMoveEnded() && !Controller.DidMoveReachGoal())
		{
			bMoveRequested = false;
			NextMoveTime = TaskTime + RetrySeconds;
		}
	}
}

// ---------------------------------------------------------------------------
// Idle


namespace PDOctoIdle
{
	/** 대기 동작이 있으면 하나를 무작위로 골라 끝까지 재생한다. 재생하면 true. */
	bool StartMotion(APDOctoAIController& Controller, FPDOctoIdleTaskData& Data)
	{
		APDOcto* Octo = Controller.GetOcto();
		const int32 Count = Octo ? Octo->GetConfig().IdleMotions.Num() : 0;
		if (Count <= 0) return false;
		const float Length = Octo->PlayIdleMotion(FMath::RandRange(0, Count - 1));
		if (Length <= 0.0f) return false;
		Data.MotionEndTime = Data.TaskTime + Length;
		return true;
	}
}

void FPDOctoIdleTask::Begin(APDOctoAIController& Controller, FInstanceDataType& Data)
{
	Data = FInstanceDataType();
	Controller.ClearTarget();
	Controller.SetFaceMoveDirection(true);
	// 대기 중에는 느린 걸음으로 돌아다닌다. 나갈 때 들어오기 전 속도로 되돌린다.
	if (UCharacterMovementComponent* Movement = Controller.GetOcto()->GetCharacterMovement())
	{
		Data.SavedWalkSpeed = Movement->MaxWalkSpeed;
		Movement->MaxWalkSpeed = Controller.GetConfig().IdleWanderSpeed;
	}
	// 처음에는 그 자리에서 대기 동작부터 한다.
	PDOctoIdle::StartMotion(Controller, Data);
}

EStateTreeRunStatus FPDOctoIdleTask::Step(APDOctoAIController& Controller, FInstanceDataType& Data, const float StepSeconds)
{
	Data.TaskTime += StepSeconds;
	// 레이드 초기화 전이면 단서를 남겨 두지 않는다(초기화 뒤 오래된 피격으로 교전하지 않는다).
	if (!Controller.CanEngage())
	{
		Controller.ClearEngageClues();
	}
	else if (AActor* Found = Controller.FindEngageTarget(StepSeconds); Found && Controller.Engage(Found))
	{
		// 교전 시작: Octo Has Target 조건이 추격으로 보낸다(나갈 때 동작·이동·속도를 정리한다).
		return EStateTreeRunStatus::Running;
	}

	// 대기 동작 재생 중: 끝날 때까지 기다린다.
	if (Data.MotionEndTime >= 0.0f)
	{
		if (Data.TaskTime < Data.MotionEndTime) return EStateTreeRunStatus::Running;
		Data.MotionEndTime = -1.0f;
		Controller.GetOcto()->StopIdleMotion();
	}
	// 돌아다니는 중: 도착·실패로 끝나면 그 자리에서 대기 동작. 실패면 잠시 뒤 다시 찾는다.
	if (Data.bMoving)
	{
		if (!Controller.IsMoveEnded()) return EStateTreeRunStatus::Running;
		Data.bMoving = false;
		if (!Controller.DidMoveReachGoal()) Data.NextMoveTime = Data.TaskTime + Controller.GetConfig().IdleWanderRetrySeconds;
		PDOctoIdle::StartMotion(Controller, Data);
		return EStateTreeRunStatus::Running;
	}
	if (Data.TaskTime < Data.NextMoveTime) return EStateTreeRunStatus::Running;

	// 다음 지점으로 간다. 지점이 없거나 바로 실패하면 대기 동작을 하고 잠시 뒤 다시 찾는다.
	FVector Point;
	if (Controller.FindIdleWanderPoint(Point))
	{
		Controller.MoveToGoal(Point, Controller.GetConfig().IdleWanderAcceptanceRadius);
		Data.bMoving = !Controller.IsMoveEnded();
		if (Data.bMoving) return EStateTreeRunStatus::Running;
	}
	Data.NextMoveTime = Data.TaskTime + Controller.GetConfig().IdleWanderRetrySeconds;
	PDOctoIdle::StartMotion(Controller, Data);
	return EStateTreeRunStatus::Running;
}

void FPDOctoIdleTask::End(APDOctoAIController& Controller, FInstanceDataType& Data)
{
	APDOcto* Octo = Controller.GetOcto();
	if (!Octo) return;
	Octo->StopIdleMotion();
	if (Data.bMoving) Controller.StopOwnMove();
	Data.bMoving = false;
	Data.MotionEndTime = -1.0f;
	if (UCharacterMovementComponent* Movement = Octo->GetCharacterMovement(); Movement && Data.SavedWalkSpeed >= 0.0f)
	{
		Movement->MaxWalkSpeed = Data.SavedWalkSpeed;
	}
	Data.SavedWalkSpeed = -1.0f;
}

void FPDOctoIdleTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	if (APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner()); Controller && Controller->GetOcto())
	{
		End(*Controller, Context.GetInstanceData(*this));
	}
}

EStateTreeRunStatus FPDOctoIdleTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return Cast<APDOctoAIController>(Context.GetOwner()) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
	Begin(*Controller, Context.GetInstanceData(*this));
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDOctoIdleTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return EStateTreeRunStatus::Running;
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	float StepSeconds = 0.0f;
	if (!PDOctoStateTree::ConsumeDecision(Data.DecisionElapsed, DeltaTime, Controller->GetConfig().DecisionIntervalSeconds, StepSeconds))
	{
		return EStateTreeRunStatus::Running;
	}
	return Step(*Controller, Data, StepSeconds);
}

// ---------------------------------------------------------------------------
// Chase

void FPDOctoChaseTask::Begin(APDOctoAIController& Controller, FInstanceDataType& Data)
{
	Data = FInstanceDataType();
	// 추격은 표적을 주시한다(컨트롤러 회전). 대기·수색·귀환의 이동 방향 회전을 되돌린다.
	Controller.SetFaceMoveDirection(false);
	Controller.ClearSelectedAttack();
}

EStateTreeRunStatus FPDOctoChaseTask::Step(APDOctoAIController& Controller, FInstanceDataType& Data, const float StepSeconds)
{
	const UPDOctoConfigData& Config = Controller.GetConfig();
	// 공격 사이의 표적 갱신(D10): 유지시간 동안은 현재 표적, 지났거나 무효·가려지면 점수(최근 피해·근접 위협·거리)로 다시 고른다.
	AActor* Target = Controller.UpdateCombatTarget();
	if (!Target)
	{
		// 보이는 유효 플레이어가 없다: 마지막 목격 위치(마지막으로 본 순간의 위치)부터 수색한다.
		Controller.ClearSelectedAttack();
		Controller.GetTargetSensing()->MarkTargetLost();
		Controller.StopOwnMove();
		Controller.ClearTarget();
		return EStateTreeRunStatus::Succeeded;
	}
	// 패턴 선택(D10). 고른 공격은 Octo Selected Attack 조건이 그 공격 상태로 보낸다. 없으면 계속 추격한다.
	Controller.UpdateSelectedAttack();

	const APDOcto* Octo = Controller.GetOcto();
	// 표면 거리 기준이다(액터 추적 이동의 도착 거리와 같은 기준). 몸이 커져도 정지 간격이 유지된다.
	if (Octo->GetSurfaceDistance2D(*Target) <= Config.ChaseStopDistance)
	{
		// 정지 거리 안이면 멈춰 주시한다. 다음 이동은 대기 없이 요청할 수 있다.
		if (!Controller.IsMoveEnded()) Controller.StopOwnMove();
		Data.bMoveRequested = false;
		Data.NextMoveTime = 0.0f;
		Data.TaskTime += StepSeconds;
		return EStateTreeRunStatus::Running;
	}
	// 같은 표적을 향한 진행 중 이동은 다시 요청하지 않는다(액터 추적 이동이 표적을 따라간다).
	// 다른 표적을 향하던 이동은 멈추고 재요청 대기 없이 바로 새 표적으로 출발한다.
	if (!Controller.IsMoveEnded() && Controller.GetMoveGoalActor() != Target)
	{
		Controller.StopOwnMove();
		Data.bMoveRequested = false;
		Data.NextMoveTime = 0.0f;
	}
	PDOctoStateTree::UpdateRetryMove(Controller, Data.TaskTime, Data.NextMoveTime, Data.bMoveRequested, StepSeconds,
		Config.ChaseRetrySeconds, [&Controller, Target, &Config]()
		{
			Controller.MoveToGoal(Target->GetActorLocation(), Config.ChaseStopDistance, Target);
		});
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDOctoChaseTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return Cast<APDOctoAIController>(Context.GetOwner()) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Begin(*Controller, Data);
	// 진입 판단을 바로 한 번 해 표적 쪽으로 출발한다.
	return Step(*Controller, Data, 0.0f);
}

EStateTreeRunStatus FPDOctoChaseTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return EStateTreeRunStatus::Running;
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	float StepSeconds = 0.0f;
	if (!PDOctoStateTree::ConsumeDecision(Data.DecisionElapsed, DeltaTime, Controller->GetConfig().DecisionIntervalSeconds, StepSeconds))
	{
		return EStateTreeRunStatus::Running;
	}
	return Step(*Controller, Data, StepSeconds);
}

// ---------------------------------------------------------------------------
// Search

void FPDOctoSearchTask::Begin(APDOctoAIController& Controller, FInstanceDataType& Data)
{
	Data = FInstanceDataType();
	Controller.ClearTarget();
	Controller.SetFaceMoveDirection(true);
	const UPDAITargetSensingComponent* Sensing = Controller.GetTargetSensing();
	if (Sensing->HasLastSeenLocation())
	{
		Controller.MoveToGoal(Sensing->GetLastSeenLocation(), Controller.GetConfig().SearchAcceptanceRadius);
	}
	else
	{
		// 단서가 없으면 이동하지 않은 것으로 보고 현재 자리에서 살핀다.
		Controller.StopOwnMove();
	}
}

EStateTreeRunStatus FPDOctoSearchTask::Step(APDOctoAIController& Controller, FInstanceDataType& Data, const float StepSeconds)
{
	// 보이는 유효 플레이어(표적 점수가 가장 높은 대상)가 먼저, 없으면 유효 피격의 공격자. 표적이 생기면 Octo Has Target 조건이 추격으로 보낸다.
	AActor* Found = Controller.SelectBestTarget();
	if (!Found) Found = Controller.ConsumePendingAttacker();
	if (Found)
	{
		Controller.SetCurrentTarget(Found);
		return EStateTreeRunStatus::Running;
	}

	const UPDOctoConfigData& Config = Controller.GetConfig();
	if (!Data.bApproachDone)
	{
		// 이동이 실패·중단되면 더 다가가지 못한 자리에서 살핀다. 마지막 목격 위치는 표적 캡슐 중심이므로 캡슐 중심으로 비교한다.
		const UPDAITargetSensingComponent* Sensing = Controller.GetTargetSensing();
		const bool bArrived = Controller.IsMoveEnded() || (Sensing->HasLastSeenLocation()
			&& Controller.IsSameFloorNear(Controller.GetOcto()->GetActorLocation(), Sensing->GetLastSeenLocation(), Config.SearchAcceptanceRadius));
		if (!bArrived) return EStateTreeRunStatus::Running;
		Data.bApproachDone = true;
		// 중심은 접근을 마친 발밑으로 고정한다. 접근 이동이 아직 진행 중이면 컴포넌트가 그 이동이 끝난 뒤 주변 이동을 요청한다.
		Controller.GetSearchSweep()->BeginSearch(Controller.GetOcto()->GetNavAgentLocation());
	}
	// 수색 시간은 접근을 마친 판단부터 이동·실패·재시도와 관계없이 흐른다.
	Data.SearchElapsed += StepSeconds;
	if (Data.SearchElapsed >= Config.SearchSeconds) return EStateTreeRunStatus::Succeeded;
	Controller.GetSearchSweep()->UpdateSearch(StepSeconds);
	return EStateTreeRunStatus::Running;
}

void FPDOctoSearchTask::End(APDOctoAIController& Controller)
{
	// 수색 이동·속도만 정리한다. 다음 상태(추격·귀환)의 이동 요청은 그 상태가 낸다.
	Controller.GetSearchSweep()->EndSearch();
}

EStateTreeRunStatus FPDOctoSearchTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return Cast<APDOctoAIController>(Context.GetOwner()) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
	Begin(*Controller, Context.GetInstanceData(*this));
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDOctoSearchTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return EStateTreeRunStatus::Running;
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	float StepSeconds = 0.0f;
	if (!PDOctoStateTree::ConsumeDecision(Data.DecisionElapsed, DeltaTime, Controller->GetConfig().DecisionIntervalSeconds, StepSeconds))
	{
		return EStateTreeRunStatus::Running;
	}
	return Step(*Controller, Data, StepSeconds);
}

void FPDOctoSearchTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	if (APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner())) End(*Controller);
}

// ---------------------------------------------------------------------------
// Return

void FPDOctoReturnTask::Begin(APDOctoAIController& Controller, FInstanceDataType& Data)
{
	Data = FInstanceDataType();
	Controller.ClearTarget();
	Controller.SetFaceMoveDirection(true);
	Controller.GetTargetSensing()->ClearLastSeen();
	APDOcto* Octo = Controller.GetOcto();
	Octo->SetEncounterPhase(EPDBossEncounterPhase::Returning);
	Controller.MoveToGoal(Octo->GetHomeLocation(), Controller.GetConfig().HomeAcceptanceRadius);
	Data.bMoveRequested = true;
}

EStateTreeRunStatus FPDOctoReturnTask::Step(APDOctoAIController& Controller, FInstanceDataType& Data, const float StepSeconds)
{
	// 재발견·유효 피격이 도착보다 먼저다. 교전 단계로 바꾸고 표적을 정한다.
	if (AActor* Found = Controller.FindEngageTarget(StepSeconds))
	{
		if (Controller.Engage(Found)) return EStateTreeRunStatus::Running;
	}
	APDOcto* Octo = Controller.GetOcto();
	const UPDOctoConfigData& Config = Controller.GetConfig();
	// 귀환 완료는 실제 시작 위치까지의 거리로만 판정한다. 이동 성공 알림은 부분 경로 끝일 수 있다.
	if (Controller.IsSameFloorNear(Octo->GetNavAgentLocation(), Octo->GetHomeLocation(), Config.HomeAcceptanceRadius))
	{
		Controller.StopOwnMove();
		Octo->SetActorRotation(Octo->GetHomeRotation());
		Controller.SetControlRotation(Octo->GetHomeRotation());
		// 기반의 귀환 초기화: HP 회복(bRestoreHealthOnReturn), 피해 참여 초기화, 대기 단계.
		// 성공하면 옥토 전용 페이즈(변신 예약·이력·크기·배율)도 1페이즈로 되돌린다(D13).
		if (Octo->ResetEncounterAtHome())
		{
			if (UPDOctoPhaseComponent* Phase = Octo->GetPhaseComponent()) Phase->ResetPhase();
		}
		Controller.ClearEngageClues();
		return EStateTreeRunStatus::Succeeded;
	}
	PDOctoStateTree::UpdateRetryMove(Controller, Data.TaskTime, Data.NextMoveTime, Data.bMoveRequested, StepSeconds,
		Config.ReturnRetrySeconds, [&Controller, Octo, &Config]()
		{
			Controller.MoveToGoal(Octo->GetHomeLocation(), Config.HomeAcceptanceRadius);
		});
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDOctoReturnTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return Cast<APDOctoAIController>(Context.GetOwner()) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
	Begin(*Controller, Context.GetInstanceData(*this));
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDOctoReturnTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return EStateTreeRunStatus::Running;
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	float StepSeconds = 0.0f;
	if (!PDOctoStateTree::ConsumeDecision(Data.DecisionElapsed, DeltaTime, Controller->GetConfig().DecisionIntervalSeconds, StepSeconds))
	{
		return EStateTreeRunStatus::Running;
	}
	return Step(*Controller, Data, StepSeconds);
}

// ---------------------------------------------------------------------------
// Melee

bool FPDOctoMeleeTask::Begin(APDOctoAIController& Controller)
{
	// 추격 이동을 멈추고 근접을 시작한다. 진행·판정·타이머는 공격 컴포넌트가 맡는다.
	Controller.StopOwnMove();
	Controller.ClearSelectedAttack();
	UPDOctoAttackComponent* Attack = Controller.GetOcto()->GetAttack();
	if (!Attack) return false;
	// 돌진 정상 종료 뒤 예약된 연계 대상이 있으면 그 대상을 표적·주시로 삼는다(공격 사이의 표적 변경, D07·D10).
	if (AActor* Combo = Attack->GetPendingComboTarget(); Combo && Controller.IsEligibleTarget(Combo))
	{
		Controller.SetCurrentTarget(Combo);
		return Attack->StartMelee(Combo);
	}
	return Controller.HasCombatTarget() && Attack->StartMelee(Controller.GetCurrentTarget());
}

// ---------------------------------------------------------------------------
// Charge

bool FPDOctoChargeTask::Begin(APDOctoAIController& Controller)
{
	// 추격 이동을 멈추고 현재 표적에게 돌진을 시작한다. 진행·이동·판정은 공격 컴포넌트가 맡는다.
	Controller.StopOwnMove();
	Controller.ClearSelectedAttack();
	UPDOctoAttackComponent* Attack = Controller.GetOcto()->GetAttack();
	return Attack && Controller.HasCombatTarget() && Attack->StartCharge(Controller.GetCurrentTarget());
}

EStateTreeRunStatus FPDOctoChargeTask::Step(const APDOctoAIController& Controller)
{
	UPDOctoAttackComponent* Attack = Controller.GetOcto() ? Controller.GetOcto()->GetAttack() : nullptr;
	if (!Attack) return EStateTreeRunStatus::Failed;
	if (Attack->IsAttacking()) return EStateTreeRunStatus::Running;
	// 정상 종료이고 연계 대상이 있으면 Succeeded(→ 연계 근접), 아니면 Failed(→ 추격).
	return Attack->PrepareCombo() ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDOctoChargeTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return Cast<APDOctoAIController>(Context.GetOwner()) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
	return Begin(*Controller) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDOctoChargeTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	const APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	return Controller ? Step(*Controller) : EStateTreeRunStatus::Running;
}

void FPDOctoChargeTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	// 끝나기 전에 상태를 떠나면 즉시 정리한다. 끝난 공격(연계 예약 포함)에는 아무것도 하지 않는다.
	if (const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner()); Controller && Controller->GetOcto())
	{
		if (UPDOctoAttackComponent* Attack = Controller->GetOcto()->GetAttack()) Attack->CancelAttack();
	}
}

bool FPDOctoCanChargeCondition::Test(const APDOctoAIController& Controller)
{
	// 거리·재사용 대기는 매번, 직선 경로 검사는 설정 간격마다만 한다.
	const APDOcto* Octo = Controller.GetOcto();
	const UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	return Attack && !Controller.IsStopped() && Controller.HasCombatTarget() && Attack->CanStartCharge(Controller.GetCurrentTarget());
}

bool FPDOctoCanChargeCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner());
	return Controller && Test(*Controller);
}

// ---------------------------------------------------------------------------
// Leap

bool FPDOctoLeapTask::Begin(APDOctoAIController& Controller)
{
	// 추격 이동을 멈추고 현재 표적에게 도약을 시작한다. 진행·비행·판정은 공격 컴포넌트가 맡는다.
	Controller.StopOwnMove();
	Controller.ClearSelectedAttack();
	UPDOctoAttackComponent* Attack = Controller.GetOcto()->GetAttack();
	return Attack && Controller.HasCombatTarget() && Attack->StartLeap(Controller.GetCurrentTarget());
}

EStateTreeRunStatus FPDOctoLeapTask::Step(const APDOctoAIController& Controller)
{
	const UPDOctoAttackComponent* Attack = Controller.GetOcto() ? Controller.GetOcto()->GetAttack() : nullptr;
	if (!Attack) return EStateTreeRunStatus::Failed;
	if (Attack->IsAttacking()) return EStateTreeRunStatus::Running;
	return Attack->GetLastResult() == EPDOctoAttackResult::Completed ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDOctoLeapTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return Cast<APDOctoAIController>(Context.GetOwner()) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
	return Begin(*Controller) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDOctoLeapTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	const APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	return Controller ? Step(*Controller) : EStateTreeRunStatus::Running;
}

void FPDOctoLeapTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	// 끝나기 전에 상태를 떠나면 즉시 정리한다(날던 중이면 중력을 되돌린다). 끝난 공격에는 아무것도 하지 않는다.
	if (const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner()); Controller && Controller->GetOcto())
	{
		if (UPDOctoAttackComponent* Attack = Controller->GetOcto()->GetAttack()) Attack->CancelAttack();
	}
}

bool FPDOctoCanLeapCondition::Test(const APDOctoAIController& Controller)
{
	// 거리·재사용 대기는 매번, 착지점·돌진 경로 검사는 설정 간격마다만 한다.
	const APDOcto* Octo = Controller.GetOcto();
	const UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	return Attack && !Controller.IsStopped() && Controller.HasCombatTarget() && Attack->CanStartLeap(Controller.GetCurrentTarget());
}

bool FPDOctoCanLeapCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner());
	return Controller && Test(*Controller);
}

// ---------------------------------------------------------------------------
// Throw

bool FPDOctoThrowTask::Begin(APDOctoAIController& Controller)
{
	// 추격 이동을 멈추고 현재 표적에게 투척을 시작한다. 진행·돌·판정은 공격 컴포넌트가 맡는다.
	Controller.StopOwnMove();
	Controller.ClearSelectedAttack();
	UPDOctoAttackComponent* Attack = Controller.GetOcto()->GetAttack();
	return Attack && Controller.HasCombatTarget() && Attack->StartThrow(Controller.GetCurrentTarget());
}

EStateTreeRunStatus FPDOctoThrowTask::Step(const APDOctoAIController& Controller)
{
	const UPDOctoAttackComponent* Attack = Controller.GetOcto() ? Controller.GetOcto()->GetAttack() : nullptr;
	if (!Attack) return EStateTreeRunStatus::Failed;
	if (Attack->IsAttacking()) return EStateTreeRunStatus::Running;
	return Attack->GetLastResult() == EPDOctoAttackResult::Completed ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDOctoThrowTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return Cast<APDOctoAIController>(Context.GetOwner()) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
	return Begin(*Controller) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDOctoThrowTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	const APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	return Controller ? Step(*Controller) : EStateTreeRunStatus::Running;
}

void FPDOctoThrowTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	// 끝나기 전에 상태를 떠나면 즉시 정리한다(남은 돌 포함). 끝난 공격에는 아무것도 하지 않는다(날아가는·꽂힌 돌은 남는다).
	if (const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner()); Controller && Controller->GetOcto())
	{
		if (UPDOctoAttackComponent* Attack = Controller->GetOcto()->GetAttack()) Attack->CancelAttack();
	}
}

bool FPDOctoCanThrowCondition::Test(const APDOctoAIController& Controller)
{
	// 거리·재사용 대기는 매번, 직선 검사는 설정 간격마다만 한다.
	const APDOcto* Octo = Controller.GetOcto();
	const UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	return Attack && !Controller.IsStopped() && Controller.HasCombatTarget() && Attack->CanStartThrow(Controller.GetCurrentTarget());
}

bool FPDOctoCanThrowCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner());
	return Controller && Test(*Controller);
}

EStateTreeRunStatus FPDOctoMeleeTask::Step(const APDOctoAIController& Controller)
{
	const UPDOctoAttackComponent* Attack = Controller.GetOcto() ? Controller.GetOcto()->GetAttack() : nullptr;
	if (!Attack) return EStateTreeRunStatus::Failed;
	if (Attack->IsAttacking()) return EStateTreeRunStatus::Running;
	return Attack->GetLastResult() == EPDOctoAttackResult::Completed ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
}

void FPDOctoMeleeTask::End(const APDOctoAIController& Controller)
{
	// 공격이 끝나기 전에 상태를 떠나면(정지·다른 전환) 즉시 정리한다. 끝난 공격에는 아무것도 하지 않는다.
	if (UPDOctoAttackComponent* Attack = Controller.GetOcto() ? Controller.GetOcto()->GetAttack() : nullptr)
	{
		Attack->CancelAttack();
	}
}

EStateTreeRunStatus FPDOctoMeleeTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return Cast<APDOctoAIController>(Context.GetOwner()) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
	return Begin(*Controller) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDOctoMeleeTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	// 완료 여부만 읽는다(판단 간격 없음). 정지(사망·레이드 종료)는 컨트롤러가 StateTree를 멈춘다.
	const APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	return Controller ? Step(*Controller) : EStateTreeRunStatus::Running;
}

void FPDOctoMeleeTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	if (const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner()); Controller && Controller->GetOcto())
	{
		End(*Controller);
	}
}

bool FPDOctoCanMeleeCondition::Test(const APDOctoAIController& Controller)
{
	// 가벼운 검사만 한다(거리·높이·대기). 가림 검사는 고정 시점에 한다.
	const APDOcto* Octo = Controller.GetOcto();
	const UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	return Attack && !Controller.IsStopped() && Controller.HasCombatTarget() && Attack->CanStartMelee(Controller.GetCurrentTarget());
}

bool FPDOctoCanMeleeCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner());
	return Controller && Test(*Controller);
}

// ---------------------------------------------------------------------------
// Condition

bool FPDOctoHasTargetCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner());
	return Controller && !Controller->IsStopped() && Controller->HasCombatTarget();
}

bool FPDOctoSelectedAttackCondition::Test(const APDOctoAIController& Controller, const EPDOctoAttackType AttackType)
{
	return !Controller.IsStopped() && AttackType != EPDOctoAttackType::None && Controller.GetSelectedAttack() == AttackType;
}

bool FPDOctoSelectedAttackCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner());
	return Controller && Test(*Controller, AttackType);
}

// ---------------------------------------------------------------------------
// Transform

bool FPDOctoTransformTask::Begin(APDOctoAIController& Controller)
{
	// 추격 이동을 멈추고 변신을 시작한다(남은 돌 정리·무적·성장은 페이즈 컴포넌트가 맡는다).
	Controller.StopOwnMove();
	Controller.ClearSelectedAttack();
	UPDOctoPhaseComponent* Phase = Controller.GetOcto()->GetPhaseComponent();
	return Phase && Phase->BeginTransform();
}

EStateTreeRunStatus FPDOctoTransformTask::Step(const APDOctoAIController& Controller)
{
	UPDOctoPhaseComponent* Phase = Controller.GetOcto() ? Controller.GetOcto()->GetPhaseComponent() : nullptr;
	if (!Phase) return EStateTreeRunStatus::Failed;
	// 변신 시간이 끝나면 2페이즈(무적 해제), 그 뒤 재개 대기가 끝나면 추격으로 돌아간다.
	if (!Phase->TryCompleteTransform()) return EStateTreeRunStatus::Running;
	return Phase->IsResumeWaitOver() ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

void FPDOctoTransformTask::End(const APDOctoAIController& Controller)
{
	// 변신 중에 상태를 떠나면(정지 등) 2페이즈 크기로 바로 끝내고 무적을 푼다. 끝난 변신에는 아무것도 하지 않는다.
	if (UPDOctoPhaseComponent* Phase = Controller.GetOcto() ? Controller.GetOcto()->GetPhaseComponent() : nullptr)
	{
		Phase->StopTransform();
	}
}

EStateTreeRunStatus FPDOctoTransformTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	if (!Controller) return Cast<APDOctoAIController>(Context.GetOwner()) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
	return Begin(*Controller) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDOctoTransformTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	const APDOctoAIController* Controller = PDOctoStateTree::GetActiveController(Context);
	return Controller ? Step(*Controller) : EStateTreeRunStatus::Running;
}

void FPDOctoTransformTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	if (const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner()); Controller && Controller->GetOcto())
	{
		End(*Controller);
	}
}

bool FPDOctoTransformReadyCondition::Test(const APDOctoAIController& Controller)
{
	const APDOcto* Octo = Controller.GetOcto();
	const UPDOctoPhaseComponent* Phase = Octo ? Octo->GetPhaseComponent() : nullptr;
	const UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	return Phase && Attack && !Controller.IsStopped() && Phase->IsTransformPending() && !Attack->IsAttacking();
}

bool FPDOctoTransformReadyCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const APDOctoAIController* Controller = Cast<APDOctoAIController>(Context.GetOwner());
	return Controller && Test(*Controller);
}
