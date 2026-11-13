#include "PDZombieStateTreeTasks.h"

#include "PDZombie.h"
#include "PDZombieController.h"
#include "PDZombieSubsystem.h"
#include "NavigationData.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeAsyncExecutionContext.h"

namespace PDZombieTaskRules
{
	constexpr float MoveRetrySeconds = 1.0f;
	/** 같은 목적지로 연속 실패하면 그 목적지는 포기한다. */
	constexpr int32 MaxMoveFailures = 3;
	/** 추적 중 이동 재요청 간격. 이미 도달했어도 표적이 움직이면 다시 따라붙는다. */
	constexpr float ChaseRequestInterval = 0.2f;
	constexpr float ChaseGoalChangeTolerance = 200.0f;
	/** 포위 자리 도착 판정 거리. 자리는 표적이 움직이면 계속 바뀌어 짧은 간격으로 다시 요청한다. */
	constexpr float ApproachAcceptance = 50.0f;
	/** 파견 개체가 이 거리(수평) 안에 들면 동굴 출구를 지난 것으로 본다. */
	constexpr float DispatchExitAcceptance = 150.0f;
	constexpr float NoiseGoalChangeTolerance = 50.0f;
	/** 소리 조사 도착 후 돌아보는 지점 도착 거리. */
	constexpr float SweepPointAcceptance = 100.0f;
	constexpr float SearchGoalChangeTolerance = 50.0f;
	constexpr float SearchGoalUpdateInterval = 0.35f;
	constexpr float NavFloorTolerance = 60.0f;
	constexpr float FallbackFloorExtent = 180.0f;
	constexpr float FallbackSideOffset = 260.0f;
	constexpr float MinFallbackProgress = 60.0f;
	constexpr float ReturnRetryDelay = 5.0f;

	enum class EMoveStatus : uint8 { None, Pending, Finished, Failed };

	float Now(const AActor& Actor) { return Actor.GetWorld()->GetTimeSeconds(); }

	void ResetMove(FPDZombieMoveData& Data)
	{
		Data.MoveRequestID = FAIRequestID();
		Data.NextMoveRequestTime = 0.0f;
		Data.NextApproachTime = 0.0f;
		Data.ConsecutiveMoveFailures = 0;
		Data.bHasGoal = false;
		Data.GoalActor.Reset();
		Data.bWaiting = false;
		Data.bSearching = false;
	}

	/** 이 태스크가 요청한 이동의 상태. 경로 이동 중 실패했으면 실패 시점부터 재시도 시간을 기다린다. */
	EMoveStatus UpdateMove(const APDZombieController& Controller, FPDZombieMoveData& Data)
	{
		if (!Data.MoveRequestID.IsValid()) return EMoveStatus::None;
		float FailureTime = 0.0f;
		if (Controller.GetMoveFailureTime(Data.MoveRequestID, FailureTime))
		{
			Data.NextMoveRequestTime = FMath::Max(Data.NextMoveRequestTime, FailureTime + MoveRetrySeconds);
			Data.MoveRequestID = FAIRequestID();
			++Data.ConsecutiveMoveFailures;
			return EMoveStatus::Failed;
		}
		if (Controller.GetCurrentMoveRequestID().GetID() == Data.MoveRequestID.GetID() &&
			Controller.GetMoveStatus() != EPathFollowingStatus::Idle) return EMoveStatus::Pending;
		Data.MoveRequestID = FAIRequestID();
		return EMoveStatus::Finished;
	}

	void HandleMoveRequest(const APDZombieController& Controller, FPDZombieMoveData& Data,
		const EPathFollowingRequestResult::Type Result, const float Time)
	{
		if (Result == EPathFollowingRequestResult::RequestSuccessful)
		{
			Data.MoveRequestID = Controller.GetCurrentMoveRequestID();
		}
		else if (Result == EPathFollowingRequestResult::Failed)
		{
			Data.NextMoveRequestTime = Time + MoveRetrySeconds;
			++Data.ConsecutiveMoveFailures;
		}
	}

	void StopOwnMove(APDZombieController* Controller, FPDZombieMoveData& Data)
	{
		if (IsValid(Controller) && Data.MoveRequestID.IsValid() &&
			Controller->GetCurrentMoveRequestID().GetID() == Data.MoveRequestID.GetID())
		{
			Controller->StopMovement();
		}
		Data.MoveRequestID = FAIRequestID();
	}

	bool IsNearGoal(const APawn& Pawn, const FVector& Goal, const float Radius, const bool bGoalOnNavMesh)
	{
		const FVector Origin = bGoalOnNavMesh ? Pawn.GetNavAgentLocation() : Pawn.GetActorLocation();
		const float HeightTolerance = bGoalOnNavMesh ? NavFloorTolerance : Pawn.GetSimpleCollisionHalfHeight() + 25.0f;
		return FVector::DistSquared2D(Origin, Goal) <= FMath::Square(Radius) &&
			FMath::Abs(Origin.Z - Goal.Z) <= HeightTolerance;
	}

	/**
	 * 목적지로 이동을 요청·유지하고 도착했으면 true. 이동이 끝났는데 닿지 못했으면(부분 경로 등) 실패로 센다.
	 * 실패 횟수는 호출자가 MaxMoveFailures와 비교해 목적지를 포기한다.
	 */
	bool MoveToward(APDZombieController& Controller, FPDZombieMoveData& Data, const FVector& Goal, const float Radius,
		const bool bGoalOnNavMesh = false)
	{
		const APawn* Pawn = Controller.GetPawn();
		if (!Pawn) return false;
		if (IsNearGoal(*Pawn, Goal, Radius, bGoalOnNavMesh))
		{
			StopOwnMove(&Controller, Data);
			return true;
		}
		const EMoveStatus Status = UpdateMove(Controller, Data);
		if (Status == EMoveStatus::Pending) return false;
		if (Status == EMoveStatus::Finished) ++Data.ConsecutiveMoveFailures;
		const float Time = Now(Controller);
		if (Time >= Data.NextMoveRequestTime)
		{
			const auto Result = Controller.MoveToLocation(Goal, Radius * 0.5f, true, true, !bGoalOnNavMesh, false, {}, true);
			HandleMoveRequest(Controller, Data, Result, Time);
			if (Result == EPathFollowingRequestResult::AlreadyAtGoal)
			{
				Data.NextMoveRequestTime = Time + MoveRetrySeconds;
				++Data.ConsecutiveMoveFailures;
			}
		}
		return false;
	}

	bool ProjectSearchGoal(const APawn& Pawn, const FVector& Clue, FVector& OutGoal)
	{
		UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld());
		if (!Navigation) return false;
		const FVector FeetOffset(0.0, 0.0, Pawn.GetNavAgentLocation().Z - Pawn.GetActorLocation().Z);
		FNavLocation Projected;
		if (!Navigation->ProjectPointToNavigation(Clue + FeetOffset, Projected,
			FVector(100.0, 100.0, NavFloorTolerance), &Pawn.GetNavAgentPropertiesRef())) return false;
		OutGoal = Projected.Location;
		return true;
	}

	bool FindReachableClueApproach(const APawn& Pawn, const FVector& Clue, FVector& OutGoal)
	{
		UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld());
		if (!Navigation) return false;

		const FVector Start = Pawn.GetNavAgentLocation();
		const FNavAgentProperties& Agent = Pawn.GetNavAgentPropertiesRef();
		const ANavigationData* NavData = Navigation->GetNavDataForProps(Agent, Start);
		if (!NavData) return false;

		const FVector BelowClue(Clue.X, Clue.Y, Start.Z);
		const FVector Back = (Start - BelowClue).GetSafeNormal2D();
		const FVector Side(-Back.Y, Back.X, 0.0);
		const FVector Offsets[] = {
			FVector::ZeroVector, Back * 180.0, Back * 420.0, Back * 800.0,
			Back * 280.0 + Side * FallbackSideOffset, Back * 280.0 - Side * FallbackSideOffset
		};
		double BestDistance = FVector::Dist2D(Start, BelowClue) - MinFallbackProgress;
		bool bFound = false;
		for (const FVector& Offset : Offsets)
		{
			FNavLocation Candidate;
			if (!Navigation->ProjectPointToNavigation(BelowClue + Offset, Candidate,
				FVector(120.0, 120.0, FallbackFloorExtent), NavData)) continue;

			const double Distance = FVector::Dist2D(Candidate.Location, BelowClue);
			if (Distance >= BestDistance) continue;

			FPathFindingQuery Query(&Pawn, *NavData, Start, Candidate.Location);
			Query.SetAllowPartialPaths(false);
			if (!Navigation->TestPathSync(Query)) continue;
			OutGoal = Candidate.Location;
			BestDistance = Distance;
			bFound = true;
		}
		return bFound;
	}

	void BeginSearchApproach(APDZombieController& Controller, APawn& Pawn, FPDZombieSearchData& Data, const FVector& Clue)
	{
		StopOwnMove(&Controller, Data);
		ResetMove(Data);
		Data.ClueLocation = Clue;
		Data.bHasApproachGoal = ProjectSearchGoal(Pawn, Clue, Data.Goal);
		Data.bTriedFallbackGoal = !Data.bHasApproachGoal;
		if (Data.bTriedFallbackGoal)
		{
			Data.bHasApproachGoal = FindReachableClueApproach(Pawn, Clue, Data.Goal);
		}
		Data.NextClueUpdateTime = Now(Controller) + SearchGoalUpdateInterval;
		Controller.SetSearchMovement(APDZombieController::ESearchMovement::Approach);
	}

	/** 목적지까지 경로의 첫 구간 방향(수평). 모퉁이를 돌아가는 길이면 첫 꺾임점 쪽이다. 경로가 없으면 직선 방향. */
	FVector FirstPathDirection(APawn& Pawn, const FVector& Goal)
	{
		const FVector Start = Pawn.GetActorLocation();
		if (UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld()))
		{
			if (const UNavigationPath* Path = Navigation->FindPathToLocationSynchronously(Pawn.GetWorld(), Start, Goal, &Pawn))
			{
				for (const FVector& Point : Path->PathPoints)
				{
					if (FVector::Dist2D(Point, Start) > 30.0f) return (Point - Start).GetSafeNormal2D();
				}
			}
		}
		return (Goal - Start).GetSafeNormal2D();
	}

	bool PickRandomPoint(UWorld* World, const FVector& Origin, const float Radius, FVector& OutPoint)
	{
		UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		FNavLocation Location;
		if (!Navigation || Radius <= 0.0f || !Navigation->GetRandomReachablePointInRadius(Origin, Radius, Location)) return false;
		OutPoint = Location.Location;
		return true;
	}

	void StartWait(FPDZombieMoveData& Data, const float Time, const float Seconds)
	{
		Data.bWaiting = true;
		Data.PhaseEndTime = Time + Seconds;
	}
}

// ---------------------------------------------------------------------------
// 판단 관찰

void FPDZombieObserveTask::CopyDecision(FInstanceDataType& Data)
{
	const APDZombieController* Controller = Data.Controller.Get();
	Data.bCanAttack = Controller->CanAttack();
	Data.bTargetVisible = Controller->IsTargetVisible();
	Data.bHasNoise = Controller->HasNoise();
	Data.NoiseLocation = Controller->GetNoiseLocation();
	Data.bHasLastSeen = Controller->HasLastSeen();
	Data.LastSeenLocation = Controller->GetSearchLocation();
	Data.bShouldReturnHome = Controller->ShouldReturnHome();
}

EStateTreeRunStatus FPDZombieObserveTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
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

void FPDZombieObserveTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller)) Data.Controller->OnDecisionChanged.Remove(Data.ListenerHandle);
}

// ---------------------------------------------------------------------------
// 대기·배회

EStateTreeRunStatus FPDZombieIdleTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	const APDZombieController* Controller = Data.Controller.Get();
	if (!IsValid(Controller) || !Controller->HasAuthority() || !Controller->GetZombie()) return EStateTreeRunStatus::Failed;
	PDZombieTaskRules::ResetMove(Data);
	Data.bTurning = false;
	PDZombieTaskRules::StartWait(Data, PDZombieTaskRules::Now(*Controller),
		FMath::FRandRange(Data.MinWanderWaitSeconds, FMath::Max(Data.MinWanderWaitSeconds, Data.MaxWanderWaitSeconds)));
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDZombieIdleTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDZombieController* Controller = Data.Controller.Get();
	APDZombie* Zombie = IsValid(Controller) ? Controller->GetZombie() : nullptr;
	if (!Zombie) return EStateTreeRunStatus::Failed;
	const float Time = PDZombieTaskRules::Now(*Controller);
	const float WaitSeconds = FMath::FRandRange(Data.MinWanderWaitSeconds,
		FMath::Max(Data.MinWanderWaitSeconds, Data.MaxWanderWaitSeconds));

	if (Data.bWaiting)
	{
		if (Time < Data.PhaseEndTime) return EStateTreeRunStatus::Running;
		Data.bWaiting = false;
		Data.ConsecutiveMoveFailures = 0;
		Data.bHasGoal = PDZombieTaskRules::PickRandomPoint(Controller->GetWorld(), Zombie->GetHomeLocation(),
			Data.WanderRadius, Data.Goal);
		if (!Data.bHasGoal)
		{
			PDZombieTaskRules::StartWait(Data, Time, WaitSeconds);
			return EStateTreeRunStatus::Running;
		}
		// 제자리 회전 애니메이션이 없어 걸으면서 크게 돌면 옆·뒤로 미끄러지며 출발한다. 갈 방향으로 먼저 돌아선 뒤 걷는다.
		Data.TurnDirection = PDZombieTaskRules::FirstPathDirection(*Zombie, Data.Goal);
		Data.bTurning = !Data.TurnDirection.IsNearlyZero() && Zombie->GetYawDeltaTo(Data.TurnDirection) > Zombie->GetTurnInPlaceMinAngle();
		return EStateTreeRunStatus::Running;
	}
	if (Data.bTurning)
	{
		if (Zombie->TurnInPlaceStep(Data.TurnDirection, DeltaTime)) Data.bTurning = false;
		return EStateTreeRunStatus::Running;
	}
	if (PDZombieTaskRules::MoveToward(*Controller, Data, Data.Goal, Data.AcceptanceRadius) ||
		Data.ConsecutiveMoveFailures >= PDZombieTaskRules::MaxMoveFailures)
	{
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		PDZombieTaskRules::StartWait(Data, Time, WaitSeconds);
	}
	return EStateTreeRunStatus::Running;
}

void FPDZombieIdleTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	PDZombieTaskRules::StopOwnMove(Data.Controller.Get(), Data);
}

// ---------------------------------------------------------------------------
// 소리 조사

EStateTreeRunStatus FPDZombieInvestigateTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !Data.Controller->HasAuthority() || !Data.Controller->GetZombie()) return EStateTreeRunStatus::Failed;
	PDZombieTaskRules::ResetMove(Data);
	Data.bHasNoiseGoal = false;
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FPDZombieInvestigateTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDZombieController* Controller = Data.Controller.Get();
	APDZombie* Zombie = IsValid(Controller) ? Controller->GetZombie() : nullptr;
	if (!Zombie) return EStateTreeRunStatus::Failed;
	if (!Controller->HasNoise())
	{
		Controller->RefreshDecision();
		return EStateTreeRunStatus::Succeeded;
	}
	// 새 소리가 들리면 돌아보던 중이어도 새 위치로 간다.
	const FVector NoiseLocation = Controller->GetNoiseLocation();
	if (!Data.bHasNoiseGoal || !NoiseLocation.Equals(Data.NoiseGoal, PDZombieTaskRules::NoiseGoalChangeTolerance))
	{
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		PDZombieTaskRules::ResetMove(Data);
		Controller->SetSearchMovement(APDZombieController::ESearchMovement::None);
		Data.NoiseGoal = NoiseLocation;
		Data.bHasNoiseGoal = true;
	}
	const float Time = PDZombieTaskRules::Now(*Controller);
	if (!Data.bSearching)
	{
		// 갈 수 없는 소리는 갈 수 있는 곳까지 가서 돌아본다.
		if (!PDZombieTaskRules::MoveToward(*Controller, Data, Data.NoiseGoal, Data.AcceptanceRadius) &&
			Data.ConsecutiveMoveFailures < PDZombieTaskRules::MaxMoveFailures) return EStateTreeRunStatus::Running;
		// 도착하면 주변 무작위 지점을 수색 속도로 돌아본다. 폭발처럼 큰 소리는 더 넓게·오래.
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		const float Scale = Controller->IsLoudNoise() ? Data.LoudNoiseScale : 1.0f;
		Data.bSearching = true;
		Data.bHasGoal = false;
		Data.ConsecutiveMoveFailures = 0;
		Data.SweepOrigin = Zombie->GetNavAgentLocation();
		Data.CurrentSweepRadius = Data.SweepRadius * Scale;
		Data.PhaseEndTime = Time + Data.LookSeconds * Scale;
		Controller->SetSearchMovement(APDZombieController::ESearchMovement::Sweep);
	}
	if (Time >= Data.PhaseEndTime)
	{
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		Controller->FinishInvestigation();
		return EStateTreeRunStatus::Succeeded;
	}
	if (!Data.bHasGoal)
	{
		Data.ConsecutiveMoveFailures = 0;
		Data.bHasGoal = PDZombieTaskRules::PickRandomPoint(Controller->GetWorld(), Data.SweepOrigin,
			Data.CurrentSweepRadius, Data.Goal);
		return EStateTreeRunStatus::Running;
	}
	if (PDZombieTaskRules::MoveToward(*Controller, Data, Data.Goal, PDZombieTaskRules::SweepPointAcceptance, true) ||
		Data.ConsecutiveMoveFailures >= PDZombieTaskRules::MaxMoveFailures)
	{
		Data.bHasGoal = false;
	}
	return EStateTreeRunStatus::Running;
}

void FPDZombieInvestigateTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	PDZombieTaskRules::StopOwnMove(Data.Controller.Get(), Data);
	if (Data.bSearching && IsValid(Data.Controller))
	{
		Data.Controller->SetSearchMovement(APDZombieController::ESearchMovement::None);
	}
}

// ---------------------------------------------------------------------------
// 추적

EStateTreeRunStatus FPDZombieChaseTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !Data.Controller->HasAuthority() || !Data.Controller->GetZombie()) return EStateTreeRunStatus::Failed;
	PDZombieTaskRules::ResetMove(Data);
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FPDZombieChaseTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDZombieController* Controller = Data.Controller.Get();
	APDZombie* Zombie = IsValid(Controller) ? Controller->GetZombie() : nullptr;
	if (!Zombie) return EStateTreeRunStatus::Failed;
	AActor* Target = Controller->GetTarget();
	if (!IsValid(Target))
	{
		Controller->RefreshDecision();
		return EStateTreeRunStatus::Succeeded;
	}
	if (Data.GoalActor.Get() != Target)
	{
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		PDZombieTaskRules::ResetMove(Data);
		Data.GoalActor = Target;
	}
	// 달리는 좀비는 시작 거리가 늘어난 곳에서 바로 공격해야 준비 동안 걸어갈 거리가 맞는다. 판단 주기(0.25초)를 기다리지 않고 다시 판단한다.
	if (Zombie->CanStartAttack(Target))
	{
		Controller->RefreshDecision();
		return EStateTreeRunStatus::Running;
	}
	// 파견 개체는 동굴 출구를 먼저 지난 뒤 표적에게 간다. 출구로 갈 길이 없으면 바로 표적에게 간다.
	FVector Exit;
	if (Controller->GetDispatchExit(Exit))
	{
		if (FVector::DistSquared2D(Zombie->GetActorLocation(), Exit) > FMath::Square(PDZombieTaskRules::DispatchExitAcceptance))
		{
			if (Controller->GetMoveStatus() == EPathFollowingStatus::Moving) return EStateTreeRunStatus::Running;
			const float Time = PDZombieTaskRules::Now(*Controller);
			if (Time < Data.NextMoveRequestTime) return EStateTreeRunStatus::Running;
			Data.NextMoveRequestTime = Time + PDZombieTaskRules::MoveRetrySeconds;
			// 부분 경로는 받지 않는다: 출구까지 못 가면 실패로 보고 바로 표적에게 간다.
			const auto Result = Controller->MoveToLocation(Exit, PDZombieTaskRules::DispatchExitAcceptance * 0.5f, true, true, true, true, {}, false);
			if (Result == EPathFollowingRequestResult::RequestSuccessful) return EStateTreeRunStatus::Running;
		}
		Controller->ClearDispatchExit();
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		PDZombieTaskRules::ResetMove(Data);
		Data.GoalActor = Target;
	}
	// 여러 마리가 같은 표적을 쫓으면 멀리서는 표적 앞쪽 반원에서 나눠 받은 자리로 다가가 한 줄로 몰리지 않게 한다.
	// 뒤쪽은 비워 퇴로를 남긴다. 자리는 공격 시작 거리 안쪽이라 도착하면 그 자리에서 공격하고, 가까워지면 아래 직접 추적으로 붙는다.
	FVector ApproachPoint;
	const UPDZombieSubsystem* Crowd = UPDZombieSubsystem::Get(Zombie);
	if (Crowd && Crowd->GetApproachPoint(*Zombie, *Target, ApproachPoint))
	{
		const float ApproachTime = PDZombieTaskRules::Now(*Controller);
		if (ApproachTime < Data.NextApproachTime) return EStateTreeRunStatus::Running;
		Data.NextApproachTime = ApproachTime + PDZombieTaskRules::ChaseRequestInterval;
		const auto Result = Controller->MoveToLocation(ApproachPoint, PDZombieTaskRules::ApproachAcceptance, true, true, true, true, {}, true);
		if (Result != EPathFollowingRequestResult::Failed)
		{
			Data.MoveRequestID = Result == EPathFollowingRequestResult::RequestSuccessful ? Controller->GetCurrentMoveRequestID() : FAIRequestID();
			return EStateTreeRunStatus::Running;
		}
		// 자리로 갈 길이 없으면 아래 직접 추적으로 표적에 붙는다.
	}
	// MoveToActor는 진행 중에 움직이는 표적을 따라 경로를 갱신한다. 끝난 뒤 표적이 멀어지면 다시 요청한다.
	const auto MoveStatus = PDZombieTaskRules::UpdateMove(*Controller, Data);
	if (MoveStatus == PDZombieTaskRules::EMoveStatus::Pending) return EStateTreeRunStatus::Running;
	const float Time = PDZombieTaskRules::Now(*Controller);
	const FVector TargetLocation = Target->GetActorLocation();
	if (!TargetLocation.Equals(Data.Goal, PDZombieTaskRules::ChaseGoalChangeTolerance))
	{
		Data.ConsecutiveMoveFailures = 0;
	}
	else if (MoveStatus == PDZombieTaskRules::EMoveStatus::Finished)
	{
		++Data.ConsecutiveMoveFailures;
	}
	if (Data.ConsecutiveMoveFailures >= PDZombieTaskRules::MaxMoveFailures)
	{
		Controller->FinishBlockedChase(*Target);
		return EStateTreeRunStatus::Succeeded;
	}
	if (Time >= Data.NextMoveRequestTime)
	{
		const float Acceptance = Zombie->GetAttackStartRange() * 0.5f;
		Data.Goal = TargetLocation;
		const auto Result = Controller->MoveToActor(Target, Acceptance, true, true, true, {}, true);
		PDZombieTaskRules::HandleMoveRequest(*Controller, Data, Result, Time);
		if (Result == EPathFollowingRequestResult::AlreadyAtGoal)
		{
			++Data.ConsecutiveMoveFailures;
			Data.NextMoveRequestTime = Time + PDZombieTaskRules::MoveRetrySeconds;
		}
		Data.NextMoveRequestTime = FMath::Max(Data.NextMoveRequestTime, Time + PDZombieTaskRules::ChaseRequestInterval);
	}
	return EStateTreeRunStatus::Running;
}

void FPDZombieChaseTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	PDZombieTaskRules::StopOwnMove(Data.Controller.Get(), Data);
}

// ---------------------------------------------------------------------------
// 근접 공격

EStateTreeRunStatus FPDZombieAttackTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDZombieController* Controller = Data.Controller.Get();
	APDZombie* Zombie = IsValid(Controller) ? Controller->GetZombie() : nullptr;
	if (!Zombie || !Controller->HasAuthority()) return EStateTreeRunStatus::Failed;
	PDZombieTaskRules::ResetMove(Data);
	if (Zombie->IsAttacking() || Zombie->StartAttack(Controller->GetTarget())) return Tick(Context, 0.0f);
	Controller->StopMovement();
	Controller->RefreshDecision();
	return EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDZombieAttackTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDZombieController* Controller = Data.Controller.Get();
	const APDZombie* Zombie = IsValid(Controller) ? Controller->GetZombie() : nullptr;
	if (!Zombie) return EStateTreeRunStatus::Failed;
	if (!Zombie->IsAttacking())
	{
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		Controller->RefreshDecision();
		return EStateTreeRunStatus::Succeeded;
	}
	if (Zombie->GetAttackState().Phase != EPDZombieAttackPhase::Windup)
	{
		// 기획: 후딜이 끝나면 다시 따라붙는다. 후딜에는 공격 감속으로 관성처럼 밀리며 멈춘다.
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		return EStateTreeRunStatus::Running;
	}
	// 준비 동작 동안은 멈추지 않고 표적을 따라 걸으며 휘두른다(속도는 좀비의 공격 이동 배율).
	// MoveToActor는 진행 중에 움직이는 표적을 따라 경로를 갱신하므로 끝났을 때만 다시 요청한다.
	AActor* Target = Controller->GetTarget();
	if (!IsValid(Target) ||
		PDZombieTaskRules::UpdateMove(*Controller, Data) == PDZombieTaskRules::EMoveStatus::Pending) return EStateTreeRunStatus::Running;
	const float Time = PDZombieTaskRules::Now(*Controller);
	if (Time < Data.NextMoveRequestTime) return EStateTreeRunStatus::Running;
	const auto Result = Controller->MoveToActor(Target, Zombie->GetAttackStartRange() * 0.5f, true, true, true, {}, true);
	PDZombieTaskRules::HandleMoveRequest(*Controller, Data, Result, Time);
	Data.NextMoveRequestTime = FMath::Max(Data.NextMoveRequestTime, Time + PDZombieTaskRules::ChaseRequestInterval);
	return EStateTreeRunStatus::Running;
}

void FPDZombieAttackTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	PDZombieTaskRules::StopOwnMove(Data.Controller.Get(), Data);
}

// ---------------------------------------------------------------------------
// 마지막 목격 위치 수색

EStateTreeRunStatus FPDZombieSearchTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !Data.Controller->HasAuthority() || !Data.Controller->GetZombie()) return EStateTreeRunStatus::Failed;
	PDZombieTaskRules::BeginSearchApproach(*Data.Controller, *Data.Controller->GetZombie(), Data,
		Data.Controller->GetSearchLocation());
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FPDZombieSearchTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDZombieController* Controller = Data.Controller.Get();
	APDZombie* Zombie = IsValid(Controller) ? Controller->GetZombie() : nullptr;
	if (!Zombie) return EStateTreeRunStatus::Failed;
	if (!Controller->HasLastSeen())
	{
		Controller->RefreshDecision();
		return EStateTreeRunStatus::Succeeded;
	}
	const float Time = PDZombieTaskRules::Now(*Controller);
	const FVector LatestClue = Controller->GetSearchLocation();
	const bool bWaitingForNewGoal = !Data.ClueLocation.Equals(LatestClue, PDZombieTaskRules::SearchGoalChangeTolerance);
	if (bWaitingForNewGoal && Time >= Data.NextClueUpdateTime)
	{
		PDZombieTaskRules::BeginSearchApproach(*Controller, *Zombie, Data, LatestClue);
	}

	if (!Data.bSearching)
	{
		if (Data.bHasApproachGoal &&
			!PDZombieTaskRules::MoveToward(*Controller, Data, Data.Goal, Data.AcceptanceRadius * 1.2f, true))
		{
			if (Data.ConsecutiveMoveFailures < PDZombieTaskRules::MaxMoveFailures) return EStateTreeRunStatus::Running;
			PDZombieTaskRules::StopOwnMove(Controller, Data);
			Data.bHasApproachGoal = !Data.bTriedFallbackGoal &&
				PDZombieTaskRules::FindReachableClueApproach(*Zombie, Data.ClueLocation, Data.Goal);
			Data.bTriedFallbackGoal = true;
			if (Data.bHasApproachGoal)
			{
				Data.ConsecutiveMoveFailures = 0;
				Data.NextMoveRequestTime = Time;
				return EStateTreeRunStatus::Running;
			}
		}
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		Controller->SetSearchMovement(APDZombieController::ESearchMovement::Sweep);
		const FVector Direction = (Data.ClueLocation - Zombie->GetActorLocation()).GetSafeNormal2D();
		if (!Direction.IsNearlyZero() && Data.bTriedFallbackGoal)
		{
			Zombie->SetActorRotation(Direction.Rotation());
		}
		Data.bSearching = true;
		Data.bHasGoal = false;
		Data.SweepOrigin = Zombie->GetNavAgentLocation();
		Data.ConsecutiveMoveFailures = 0;
		Data.PhaseEndTime = Time + Data.SearchSeconds;
	}
	if (Time >= Data.PhaseEndTime)
	{
		if (bWaitingForNewGoal && Time < Data.NextClueUpdateTime) return EStateTreeRunStatus::Running;
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		Controller->FinishSearch();
		return EStateTreeRunStatus::Succeeded;
	}
	if (!Data.bHasApproachGoal) return EStateTreeRunStatus::Running;
	if (!Data.bHasGoal)
	{
		Data.ConsecutiveMoveFailures = 0;
		Data.bHasGoal = PDZombieTaskRules::PickRandomPoint(Controller->GetWorld(), Data.SweepOrigin,
			Data.SearchRadius, Data.Goal);
		return EStateTreeRunStatus::Running;
	}
	if (PDZombieTaskRules::MoveToward(*Controller, Data, Data.Goal, Data.AcceptanceRadius, true) ||
		Data.ConsecutiveMoveFailures >= PDZombieTaskRules::MaxMoveFailures)
	{
		Data.bHasGoal = false;
	}
	return EStateTreeRunStatus::Running;
}

void FPDZombieSearchTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	PDZombieTaskRules::StopOwnMove(Data.Controller.Get(), Data);
	if (APDZombieController* Controller = Data.Controller.Get())
	{
		Controller->SetSearchMovement(APDZombieController::ESearchMovement::None);
	}
}

// ---------------------------------------------------------------------------
// 원래 자리 복귀

EStateTreeRunStatus FPDZombieReturnTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !Data.Controller->HasAuthority() || !Data.Controller->GetZombie()) return EStateTreeRunStatus::Failed;
	PDZombieTaskRules::ResetMove(Data);
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FPDZombieReturnTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDZombieController* Controller = Data.Controller.Get();
	APDZombie* Zombie = IsValid(Controller) ? Controller->GetZombie() : nullptr;
	if (!Zombie) return EStateTreeRunStatus::Failed;
	const bool bArrived = PDZombieTaskRules::MoveToward(*Controller, Data, Zombie->GetHomeLocation(),
		Zombie->GetHomeAcceptanceRadius());
	if (!bArrived && Data.ConsecutiveMoveFailures < PDZombieTaskRules::MaxMoveFailures) return EStateTreeRunStatus::Running;
	PDZombieTaskRules::StopOwnMove(Controller, Data);
	if (!bArrived)
	{
		Data.ConsecutiveMoveFailures = 0;
		Data.NextMoveRequestTime = PDZombieTaskRules::Now(*Controller) + PDZombieTaskRules::ReturnRetryDelay;
		return EStateTreeRunStatus::Running;
	}
	Controller->NotifyReturnedHome();
	return EStateTreeRunStatus::Succeeded;
}

void FPDZombieReturnTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	PDZombieTaskRules::StopOwnMove(Data.Controller.Get(), Data);
}
