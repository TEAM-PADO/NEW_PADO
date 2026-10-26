#include "PDBigOneStateTreeTasks.h"

#include "PDBigOne.h"
#include "PDBigOneAIController.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeAsyncExecutionContext.h"
#include "Navigation/PathFollowingComponent.h"

namespace PDBigOneTaskRules
{
	/**
	 * 이 태스크가 요청한 이동이 아직 진행 중인지 확인한다.
	 * 요청 ID로 결과를 연결하며, 경로 이동 중 실패했으면 실패 시점부터 재시도 시간을 기다린다.
	 */
	template <typename TData>
	bool IsMovePending(const APDBigOneAIController& Controller, TData& Data)
	{
		if (!Data.MoveRequestID.IsValid()) return false;
		float FailureTime = 0.0f;
		if (Controller.GetMoveFailureTime(Data.MoveRequestID, FailureTime))
		{
			Data.NextMoveRequestTime = FMath::Max(Data.NextMoveRequestTime, FailureTime + Data.MoveRetrySeconds);
			Data.MoveRequestID = FAIRequestID();
			return false;
		}
		if (Controller.GetCurrentMoveRequestID().GetID() == Data.MoveRequestID.GetID() &&
			Controller.GetMoveStatus() != EPathFollowingStatus::Idle) return true;
		// 도착했거나 외부에서 중단됐다. 도달 여부는 호출자가 HasReached로 판정한다.
		Data.MoveRequestID = FAIRequestID();
		return false;
	}

	/** 이동 요청 결과를 반영한다. AlreadyAtGoal은 HasReached와 같은 판정이므로 다음 Tick에도 다시 요청되지 않는다. */
	template <typename TData>
	void HandleMoveRequest(const APDBigOneAIController& Controller, TData& Data,
		const EPathFollowingRequestResult::Type Result, const float Now)
	{
		if (Result == EPathFollowingRequestResult::RequestSuccessful)
		{
			Data.MoveRequestID = Controller.GetCurrentMoveRequestID();
		}
		else if (Result == EPathFollowingRequestResult::Failed)
		{
			Data.NextMoveRequestTime = Now + Data.MoveRetrySeconds;
		}
	}
}

void FPDBigOneObserveTask::CopyDecision(FInstanceDataType& Data)
{
	const APDBigOneAIController* Controller = Data.Controller.Get();
	Data.Phase = Controller->GetEncounterPhase();
	Data.bHasTarget = IsValid(Controller->GetTarget());
	Data.bTargetVisible = Controller->IsTargetVisible();
	Data.bHasRecentLastSeen = Controller->HasRecentLastSeen();
	Data.LastSeenLocation = Controller->GetLastSeenLocation();
	Data.bShouldReturnHome = Controller->ShouldReturnHome();
	Data.bCanAttack = Controller->CanAttack();
}

EStateTreeRunStatus FPDBigOneObserveTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller)) return EStateTreeRunStatus::Failed;
	CopyDecision(Data);
	Data.ListenerHandle = Data.Controller->OnDecisionChanged.AddLambda([WeakContext = Context.MakeWeakExecutionContext()]()
	{
		const FStateTreeStrongExecutionContext StrongContext = WeakContext.MakeStrongExecutionContext();
		if (FInstanceDataType* Current = StrongContext.GetInstanceDataPtr<FInstanceDataType>())
		{
			if (!IsValid(Current->Controller)) return;
			CopyDecision(*Current);
			StrongContext.BroadcastDelegate(Current->OnDecisionChanged);
		}
	});
	return EStateTreeRunStatus::Running;
}

void FPDBigOneObserveTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller)) Data.Controller->OnDecisionChanged.Remove(Data.ListenerHandle);
}

EStateTreeRunStatus FPDBigOneApproachTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !Data.Controller->HasAuthority() || !Data.Controller->GetBigOne())
	{
		return EStateTreeRunStatus::Failed;
	}
	Data.MovingTarget.Reset();
	Data.MoveRequestID = FAIRequestID();
	Data.NextMoveRequestTime = 0.0f;
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FPDBigOneApproachTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDBigOneAIController* Controller = Data.Controller.Get();
	const UPathFollowingComponent* PathFollowing = IsValid(Controller) ? Controller->GetPathFollowingComponent() : nullptr;
	if (!PathFollowing || !Controller->GetBigOne()) return EStateTreeRunStatus::Failed;

	const float Now = Controller->GetWorld()->GetTimeSeconds();
	AActor* Target = Controller->GetTarget();

	// 보이는 표적: 접근한다.
	if (IsValid(Target) && Controller->IsTargetVisible())
	{
		if (Data.MovingTarget.Get() != Target)
		{
			Data.MovingTarget = Target;
			Data.MoveRequestID = FAIRequestID();
		}
		const bool bPending = PDBigOneTaskRules::IsMovePending(*Controller, Data);
		// MoveToActor와 같은 도달 판정으로 보스와 표적의 현재 거리를 확인한다. 도달 중에는 다시 요청하지 않는다.
		if (PathFollowing->HasReached(*Target, EPathFollowingReachMode::OverlapAgentAndGoal, Data.ApproachAcceptanceRadius))
		{
			if (!bPending) Controller->StopMovement();
			return EStateTreeRunStatus::Running;
		}
		if (!bPending && Now >= Data.NextMoveRequestTime)
		{
			PDBigOneTaskRules::HandleMoveRequest(*Controller, Data, Controller->MoveToActor(
				Target, Data.ApproachAcceptanceRadius, true, true, true, {}, false), Now);
		}
		return EStateTreeRunStatus::Running;
	}

	// 숨은 활동 가능 표적: 기억이 남은 동안 마지막 목격 위치를 수색한다.
	if (Controller->HasRecentLastSeen())
	{
		const FVector Goal = Controller->GetLastSeenLocation();
		if (Data.MovingTarget.IsValid() || !Goal.Equals(Data.SearchGoal, 1.0f))
		{
			Data.MovingTarget.Reset();
			Data.SearchGoal = Goal;
			Data.MoveRequestID = FAIRequestID();
		}
		const bool bPending = PDBigOneTaskRules::IsMovePending(*Controller, Data);
		// bStopOnOverlap=false인 MoveToLocation과 같은 판정. 보스 반경을 도달 거리에 더하지 않는다.
		if (PathFollowing->HasReached(Goal, EPathFollowingReachMode::ExactLocation, Data.SearchAcceptanceRadius))
		{
			if (!bPending) Controller->StopMovement();
			return EStateTreeRunStatus::Running;
		}
		if (!bPending && Now >= Data.NextMoveRequestTime)
		{
			PDBigOneTaskRules::HandleMoveRequest(*Controller, Data, Controller->MoveToLocation(
				Goal, Data.SearchAcceptanceRadius, false, true, false, true, {}, false), Now);
		}
		return EStateTreeRunStatus::Running;
	}

	return EStateTreeRunStatus::Succeeded;
}

void FPDBigOneApproachTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller)) Data.Controller->StopMovement();
	Data.MovingTarget.Reset();
}

EStateTreeRunStatus FPDBigOneReturnTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDBigOneAIController* Controller = Data.Controller.Get();
	APDBigOne* BigOne = IsValid(Controller) ? Controller->GetBigOne() : nullptr;
	if (!BigOne || !Controller->HasAuthority() || !BigOne->SetEncounterPhase(EPDBossEncounterPhase::Returning))
	{
		return EStateTreeRunStatus::Failed;
	}
	Data.NextMoveRequestTime = 0.0f;
	Data.MoveRequestID = FAIRequestID();
	Data.bArrived = false;
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FPDBigOneReturnTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDBigOneAIController* Controller = Data.Controller.Get();
	APDBigOne* BigOne = IsValid(Controller) ? Controller->GetBigOne() : nullptr;
	const UPathFollowingComponent* PathFollowing = BigOne ? Controller->GetPathFollowingComponent() : nullptr;
	if (!PathFollowing) return EStateTreeRunStatus::Failed;

	// 교전 재개는 Failed로 알린다. 복귀 중 피격되면 보스가 이미 교전으로 되돌렸다.
	if (BigOne->GetEncounterPhase() != EPDBossEncounterPhase::Returning) return EStateTreeRunStatus::Failed;
	// 활동 가능한 플레이어가 구역에 다시 들어오면 기존 체력과 참여 기록으로 재개한다.
	if (Controller->HasActivePlayerInArena())
	{
		BigOne->SetEncounterPhase(EPDBossEncounterPhase::Engaged);
		return EStateTreeRunStatus::Failed;
	}

	const FVector Home = BigOne->GetHomeLocation();
	const float AcceptanceRadius = BigOne->GetHomeAcceptanceRadius();
	const float Now = Controller->GetWorld()->GetTimeSeconds();
	const bool bPending = PDBigOneTaskRules::IsMovePending(*Controller, Data);
	// bStopOnOverlap=false인 MoveToLocation과 같은 판정으로 중앙 도착을 확인한다. 보스 반경을 도달 거리에 더하지 않는다.
	if (PathFollowing->HasReached(Home, EPathFollowingReachMode::ExactLocation, AcceptanceRadius))
	{
		Data.bArrived = true;
		Controller->StopMovement();
		// 중앙 도착 후에만 체력·참여 기록을 초기화하고 잠듦으로 돌아간다.
		return BigOne->ResetEncounterAtHome() ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
	}
	// 실패하면 체력을 초기화하지 않고 실패 시점부터 재시도 시간 뒤 다시 요청한다.
	if (!bPending && Now >= Data.NextMoveRequestTime)
	{
		PDBigOneTaskRules::HandleMoveRequest(*Controller, Data, Controller->MoveToLocation(
			Home, AcceptanceRadius, false, true, false, true, {}, false), Now);
	}
	return EStateTreeRunStatus::Running;
}

void FPDBigOneReturnTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller) && !Data.bArrived) Data.Controller->StopMovement();
}

EStateTreeRunStatus FPDBigOneAttackTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDBigOneAIController* Controller = Data.Controller.Get();
	APDBigOne* BigOne = IsValid(Controller) ? Controller->GetBigOne() : nullptr;
	Data.bRecovering = false;
	Data.RecoveryEndTime = 0.0f;
	// 공격 가능 여부는 Controller가 활동 가능 표적의 시야·마지막 목격 정보로 판정한다. 보스가 시작 순간 다시 검증한다.
	FPDBigOneAttackContext AttackContext;
	if (!BigOne || !Controller->HasAuthority() || !Controller->CanAttack() ||
		!Controller->GetAttackContext(AttackContext) || !BigOne->StartAttack(AttackContext))
	{
		return EStateTreeRunStatus::Failed;
	}
	Controller->SetAttackFocusLocked(true);
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDBigOneAttackTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDBigOneAIController* Controller = Data.Controller.Get();
	const APDBigOne* BigOne = IsValid(Controller) ? Controller->GetBigOne() : nullptr;
	if (!BigOne) return EStateTreeRunStatus::Failed;
	if (BigOne->IsAttacking()) return EStateTreeRunStatus::Running;

	const float Now = Controller->GetWorld()->GetTimeSeconds();
	if (!Data.bRecovering)
	{
		// 보스가 예고·실행을 마쳤다. 회복 동안 공격하지 않고 반격할 틈을 준다.
		Data.bRecovering = true;
		Data.RecoveryEndTime = Now + BigOne->GetLastAttackRecoverySeconds();
	}
	return Now >= Data.RecoveryEndTime ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

void FPDBigOneAttackTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller)) Data.Controller->SetAttackFocusLocked(false);
}
