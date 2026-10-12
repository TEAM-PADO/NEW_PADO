#include "PDAIStateTreeTasks.h"
#include "PDRangedEnemyController.h"
#include "PDRangedEnemy.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeAsyncExecutionContext.h"
#include "Components/SplineComponent.h"
#include "Navigation/PathFollowingComponent.h"

EStateTreeRunStatus FPDAIObserveTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller)) return EStateTreeRunStatus::Failed;
	Data.bHasVisibleTarget = Data.Controller->HasVisibleTarget();
	Data.bHasNoise = Data.Controller->HasNoiseToInvestigate();
	Data.NoiseLocation = Data.Controller->GetInvestigateLocation();
	Data.bHasLastSeenLocation = Data.Controller->HasLastSeenLocationToInvestigate();
	Data.LastSeenLocation = Data.Controller->GetLastSeenLocation();
	Data.bHasHitDirection = Data.Controller->HasHitDirectionToInvestigate();
	Data.HitDirectionLocation = Data.Controller->GetHitDirectionLocation();
	Data.ListenerHandle = Data.Controller->OnDecisionChanged.AddLambda([WeakContext = Context.MakeWeakExecutionContext()]()
	{
		const FStateTreeStrongExecutionContext StrongContext = WeakContext.MakeStrongExecutionContext();
		if (FInstanceDataType* Current = StrongContext.GetInstanceDataPtr<FInstanceDataType>())
		{
			Current->bHasVisibleTarget = Current->Controller->HasVisibleTarget();
			Current->bHasNoise = Current->Controller->HasNoiseToInvestigate();
			Current->NoiseLocation = Current->Controller->GetInvestigateLocation();
			Current->bHasLastSeenLocation = Current->Controller->HasLastSeenLocationToInvestigate();
			Current->LastSeenLocation = Current->Controller->GetLastSeenLocation();
			Current->bHasHitDirection = Current->Controller->HasHitDirectionToInvestigate();
			Current->HitDirectionLocation = Current->Controller->GetHitDirectionLocation();
			StrongContext.BroadcastDelegate(Current->OnDecisionChanged);
		}
	});
	return EStateTreeRunStatus::Running;
}

void FPDAIObserveTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller)) Data.Controller->OnDecisionChanged.Remove(Data.ListenerHandle);
}

EStateTreeRunStatus FPDAIPatrolTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !IsValid(Data.Enemy) || !Data.Controller->HasAuthority() || Data.Controller->GetPawn() != Data.Enemy.Get())
	{
		return EStateTreeRunStatus::Failed;
	}

	AActor* Route = Data.Enemy->GetPatrolRoute();
	USplineComponent* Spline = IsValid(Route) ? Route->FindComponentByClass<USplineComponent>() : nullptr;
	if (!IsValid(Spline) || Spline->GetNumberOfSplinePoints() < 2)
	{
		return EStateTreeRunStatus::Failed;
	}

	Data.PatrolSpline = Spline;
	Data.Direction = 1;
	Data.ConsecutiveMoveFailures = 0;
	Data.RemainingWaitSeconds = 0.0f;
	Data.bWaitingAtEndpoint = false;
	Data.PointIndex = 0;
	float NearestDistanceSquared = TNumericLimits<float>::Max();
	for (int32 Index = 0; Index < Spline->GetNumberOfSplinePoints(); ++Index)
	{
		const float DistanceSquared = FVector::DistSquared2D(Data.Enemy->GetActorLocation(), Spline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World));
		if (DistanceSquared < NearestDistanceSquared)
		{
			NearestDistanceSquared = DistanceSquared;
			Data.PointIndex = Index;
		}
	}

	if (NearestDistanceSquared <= FMath::Square(FMath::Max(Data.AcceptanceRadius, 1.0f)))
	{
		AdvancePoint(Data, Spline->GetNumberOfSplinePoints());
	}
	return RequestMove(Data);
}

EStateTreeRunStatus FPDAIPatrolTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !IsValid(Data.Enemy) || !Data.PatrolSpline.IsValid() || Data.Controller->GetPawn() != Data.Enemy.Get())
	{
		return EStateTreeRunStatus::Failed;
	}

	const int32 PointCount = Data.PatrolSpline->GetNumberOfSplinePoints();
	if (PointCount < 2)
	{
		return EStateTreeRunStatus::Failed;
	}
	if (Data.bWaitingAtEndpoint)
	{
		Data.RemainingWaitSeconds -= DeltaTime;
		if (Data.RemainingWaitSeconds > 0.0f)
		{
			return EStateTreeRunStatus::Running;
		}
		Data.bWaitingAtEndpoint = false;
		AdvancePoint(Data, PointCount);
		return RequestMove(Data);
	}

	// 스플라인 점과 캐릭터 캡슐 중심의 높이가 달라도 NavMesh 이동의 도착을 인정한다.
	const float DistanceSquared = FVector::DistSquared2D(Data.Enemy->GetActorLocation(), Data.GoalLocation);
	if (DistanceSquared <= FMath::Square(FMath::Max(Data.AcceptanceRadius, 1.0f)))
	{
		Data.ConsecutiveMoveFailures = 0;
		if ((Data.PointIndex == 0 || Data.PointIndex == PointCount - 1) && Data.EndpointWaitSeconds > 0.0f)
		{
			Data.Controller->StopMovement();
			Data.RemainingWaitSeconds = Data.EndpointWaitSeconds;
			Data.bWaitingAtEndpoint = true;
			return EStateTreeRunStatus::Running;
		}
	}
	else if (Data.Controller->GetMoveStatus() != EPathFollowingStatus::Idle)
	{
		return EStateTreeRunStatus::Running;
	}
	else if (++Data.ConsecutiveMoveFailures >= PointCount)
	{
		return EStateTreeRunStatus::Failed;
	}

	AdvancePoint(Data, PointCount);
	return RequestMove(Data);
}

void FPDAIPatrolTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller) && Data.Controller->GetPawn() == Data.Enemy.Get())
	{
		Data.Controller->StopMovement();
	}
	Data.PatrolSpline.Reset();
}

void FPDAIPatrolTask::AdvancePoint(FInstanceDataType& Data, const int32 PointCount)
{
	if (Data.PointIndex + Data.Direction >= PointCount || Data.PointIndex + Data.Direction < 0)
	{
		Data.Direction *= -1;
	}
	Data.PointIndex += Data.Direction;
}

EStateTreeRunStatus FPDAIPatrolTask::RequestMove(FInstanceDataType& Data)
{
	USplineComponent* Spline = Data.PatrolSpline.Get();
	if (!IsValid(Spline) || !IsValid(Data.Controller) || Spline->GetNumberOfSplinePoints() < 2)
	{
		return EStateTreeRunStatus::Failed;
	}

	const int32 PointCount = Spline->GetNumberOfSplinePoints();
	for (int32 Attempt = 0; Attempt < PointCount; ++Attempt)
	{
		Data.GoalLocation = Spline->GetLocationAtSplinePoint(Data.PointIndex, ESplineCoordinateSpace::World);
		const EPathFollowingRequestResult::Type Result = Data.Controller->MoveToLocation(
			Data.GoalLocation, FMath::Max(Data.AcceptanceRadius, 1.0f), false, true, false, true, {}, false);
		if (Result == EPathFollowingRequestResult::RequestSuccessful || Result == EPathFollowingRequestResult::AlreadyAtGoal)
		{
			return EStateTreeRunStatus::Running;
		}
		AdvancePoint(Data, PointCount);
	}
	return EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDAIAttackTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !IsValid(Data.Enemy)) return EStateTreeRunStatus::Failed;
	if (!Data.Enemy->StartAttack(Data.Controller->GetCurrentTarget())) return EStateTreeRunStatus::Failed;
	Data.Controller->BeginCombatFocus();
	return EStateTreeRunStatus::Running;
}

void FPDAIAttackTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller)) Data.Controller->EndCombatFocus();
	if (IsValid(Data.Enemy)) Data.Enemy->StopAttack();
}

EStateTreeRunStatus FPDAIClearNoiseTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller)) return EStateTreeRunStatus::Failed;
	Data.Controller->ClearInvestigateNoise();
	return EStateTreeRunStatus::Succeeded;
}

EStateTreeRunStatus FPDAIClearLastSeenTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller)) return EStateTreeRunStatus::Failed;
	Data.Controller->ClearLastSeenInvestigation();
	return EStateTreeRunStatus::Succeeded;
}
