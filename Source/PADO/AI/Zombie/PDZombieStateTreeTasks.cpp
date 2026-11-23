#include "PDZombieStateTreeTasks.h"

#include "PDZombie.h"
#include "PDZombieController.h"
#include "PDZombieStatsData.h"
#include "PDZombieSubsystem.h"
#include "Engine/World.h"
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
	// 둘레 돌기 한 걸음·최소 반경·출발 각도, 숨기 확인 간격들, 복귀 재시도는 좀비 밸런스 데이터 값(§29).
	/** 걷는 중 목적지가 이 거리 안에 들어오면 멈추지 않고 다음 자리를 잡는다. */
	constexpr float ThrowOrbitLead = 85.0f;
	constexpr float ThrowOrbitAcceptance = 12.0f;
	/** 도는 반경을 이 간격으로 맞춰 같은 원을 유지한다(걸을수록 안쪽으로 말려들지 않게). */
	constexpr float ThrowOrbitRadiusStep = 50.0f;
	/** 다음 자리까지 곧게 갈 수 없을 때 받아 주는 돌아가는 길의 최대 길이(직선 거리 배율). */
	constexpr float ThrowOrbitMaxDetourScale = 1.75f;
	/** 가려진 표적에게 던질 자리를 탐색하는 옆걸음 간격. 가까운 자리부터 좌우로 검사한다. */
	constexpr float ThrowClearanceStep = 175.0f;
	constexpr float ThrowClearanceCheckInterval = 0.5f;
	/** 투척 좀비의 조준선 판정(선 추적 2번)을 다시 하는 간격. 그 사이에는 마지막 결과를 쓴다. */
	constexpr float ThrowLineCheckInterval = 0.1f;
	constexpr float FallbackFloorExtent = 180.0f;
	constexpr float FallbackSideOffset = 260.0f;
	constexpr float MinFallbackProgress = 60.0f;
	constexpr float HidePointAcceptance = 60.0f;

	/** Blocked: 군중에 끼어 제자리에서 못 움직여 끝났다(길이 없는 Failed와 달리 실패 횟수를 세지 않는다). */
	enum class EMoveStatus : uint8 { None, Pending, Finished, Failed, Blocked };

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
		Data.bApproachBlocked = false;
		Data.HoldUntil = 0.0f;
		Data.NextPathCheckTime = 0.0f;
		Data.bThrowTargetReachable = false;
		Data.bSeekingThrowPosition = false;
		Data.NextHoldCheckTime = 0.0f;
		Data.NextClearThrowCheckTime = 0.0f;
		Data.bApproaching = false;
		Data.NextCoverCheckTime = 0.0f;
		Data.NextHidePickTime = 0.0f;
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
		// 군중에 끼어 멈춘 것은 길이 없는 것이 아니다. 실패 횟수는 세지 않고 잠시 뒤 다시 요청한다(목적지 포기는 호출자가 정한다).
		if (Controller.GetMoveBlockedTime(Data.MoveRequestID, FailureTime))
		{
			Data.NextMoveRequestTime = FMath::Max(Data.NextMoveRequestTime, FailureTime + MoveRetrySeconds);
			Data.MoveRequestID = FAIRequestID();
			return EMoveStatus::Blocked;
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
		// 목적지 이동(배회·조사·수색·숨을 자리·복귀)은 막혀도 센다: 몇 번 막히면 다른 자리를 고르거나 잠시 쉰다(닿지 못함 판정이 아님).
		if (Status == EMoveStatus::Finished || Status == EMoveStatus::Blocked) ++Data.ConsecutiveMoveFailures;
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

	/** 표적이 선 바닥까지 끝까지 이어지는 길이 있다. 표적이 내비 밖(공중 등)이면 없는 것으로 본다. */
	bool HasFullPath(const APawn& Pawn, const AActor& Target)
	{
		UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld());
		if (!Navigation) return false;
		const FVector Start = Pawn.GetNavAgentLocation();
		const ANavigationData* NavData = Navigation->GetNavDataForProps(Pawn.GetNavAgentPropertiesRef(), Start);
		if (!NavData) return false;
		const APawn* TargetPawn = Cast<APawn>(&Target);
		const FVector Feet = TargetPawn ? TargetPawn->GetNavAgentLocation() : Target.GetActorLocation();
		FNavLocation Goal;
		if (!Navigation->ProjectPointToNavigation(Feet, Goal, FVector(100.0, 100.0, NavFloorTolerance), NavData)) return false;
		FPathFindingQuery Query(&Pawn, *NavData, Start, Goal.Location);
		Query.SetAllowPartialPaths(false);
		return Navigation->TestPathSync(Query);
	}

	/**
	 * 투척 좀비가 못 닿는 높은 표적 주변을 도는 다음 걸음 자리. 표적을 중심으로 지금 반경을 유지하며 한 방향(bReversed면 반대 방향)으로
	 * 원호를 따라 ThrowOrbitStep만큼 간 내비 위 자리다(안 되면 절반). 그 자리까지 곧게 가거나 짧게 돌아갈 수 있고, 거기서도 표적이 보여야 한다.
	 */
	bool FindThrowOrbitGoal(APDZombieController& Controller, const APDZombie& Zombie, const AActor& Target, const bool bReversed, FVector& OutGoal)
	{
		UWorld* World = Zombie.GetWorld();
		UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		const FVector Start = Zombie.GetNavAgentLocation();
		const ANavigationData* Nav = Navigation ? Navigation->GetNavDataForProps(Zombie.GetNavAgentPropertiesRef(), Start) : nullptr;
		if (!Nav) return false;

		const FVector TargetLocation = Target.GetActorLocation();
		const FVector Center(TargetLocation.X, TargetLocation.Y, Start.Z);
		const FVector Radial = Start - Center;
		const double Radius = Radial.Size2D();
		if (Radius < 1.0) return false;
		// 걸음마다 지금 반경을 그대로 쓰면 목적지에 닿기 전에 다음 자리를 잡는 만큼 원 안쪽으로 조금씩 말려든다.
		// 반경을 일정 간격으로 맞춰 같은 원을 유지하고, 표적 바로 밑에서는 최소 반경까지 물러나며 돈다.
		const double OrbitRadius = FMath::Max<double>(Zombie.GetStats().ThrowOrbitMinRadius, FMath::RoundToDouble(Radius / ThrowOrbitRadiusStep) * ThrowOrbitRadiusStep);
		const FVector OrbitRadial = Radial.GetSafeNormal2D() * OrbitRadius;
		const double Side = bReversed ? -1.0 : 1.0;
		for (const double StepScale : {1.0, 0.5})
		{
			FNavLocation Goal;
			const double Angle = FMath::Min(25.0, FMath::RadiansToDegrees(Zombie.GetStats().ThrowOrbitStep * StepScale / OrbitRadius));
			const FVector Candidate = Center + OrbitRadial.RotateAngleAxis(Angle * Side, FVector::UpVector);
			if (!Navigation->ProjectPointToNavigation(Candidate, Goal, FVector(30.0, 30.0, NavFloorTolerance), Nav) ||
				FVector::DistSquared2D(Start, Goal.Location) < FMath::Square(ThrowOrbitAcceptance * 2.0f) ||
				FVector::CrossProduct(Radial, Goal.Location - Center).Z * Side <= 0.0) continue;
			// 곧게 갈 수 없으면(기둥·모서리 등) 짧게 돌아가는 길만 받는다. 벽 면처럼 크게 돌아야 하면 이 방향은 막힌 것으로 본다.
			FVector NavHit;
			if (UNavigationSystemV1::NavigationRaycast(World, Start, Goal.Location, NavHit, {}, &Controller))
			{
				FPathFindingQuery Query(&Zombie, *Nav, Start, Goal.Location);
				Query.SetAllowPartialPaths(false);
				const FPathFindingResult Path = Navigation->FindPathSync(Query);
				if (!Path.IsSuccessful() || Path.IsPartial() || !Path.Path.IsValid() ||
					Path.Path->GetLength() > FVector::Dist(Start, Goal.Location) * ThrowOrbitMaxDetourScale) continue;
			}
			if (!Zombie.CanThrowFrom(&Target, Goal.Location + (Zombie.GetActorLocation() - Start))) continue;
			OutGoal = Goal.Location;
			return true;
		}
		return false;
	}

	bool FindClearThrowPosition(APDZombieController& Controller, const APDZombie& Zombie, const AActor& Target, FVector& OutGoal)
	{
		UWorld* World = Zombie.GetWorld();
		UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		const FVector Start = Zombie.GetNavAgentLocation();
		const ANavigationData* Nav = Navigation ? Navigation->GetNavDataForProps(Zombie.GetNavAgentPropertiesRef(), Start) : nullptr;
		if (!Nav) return false;

		const FVector Forward = (Target.GetActorLocation() - Start).GetSafeNormal2D();
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward);
		const FVector BodyOffset = Zombie.GetActorLocation() - Start;
		for (const float Scale : {1.0f, -1.0f, 2.0f, -2.0f, 3.0f, -3.0f})
		{
			FNavLocation Candidate;
			FVector NavHit;
			if (!Navigation->ProjectPointToNavigation(Start + Side * (ThrowClearanceStep * Scale),
				Candidate, FVector(30.0, 30.0, NavFloorTolerance), Nav) ||
				!Zombie.CanThrowFrom(&Target, Candidate.Location + BodyOffset) ||
				UNavigationSystemV1::NavigationRaycast(World, Start, Candidate.Location, NavHit, {}, &Controller)) continue;

			OutGoal = Candidate.Location;
			return true;
		}
		return false;
	}

	/**
	 * 던질 거리 안에서 던질 자리를 지키는 한 틱. 지금 자리에서 조준선이 막히면 옆으로 옮길 자리를 찾는다.
	 * 던질 수 없고 옮길 자리도 못 찾은 채 스탯 '던질 자리 없을 때 포기 시간'이 지나면(지붕 난간 뒤 등) 컨트롤러에 던지기 대기를 걸고 false를 돌려준다.
	 * 그동안 추적 태스크는 평소처럼 쫓는다(다가가기·길 찾기·막히면 위협). 계속 맡으면 true.
	 */
	bool TickThrowPosition(APDZombieController& Controller, APDZombie& Zombie, AActor& Target,
		FPDZombieMoveData& Data, const float DeltaTime)
	{
		// 걸으며 던지는 중이면 하던 이동(다가가기)을 던지기가 끝날 때까지 이어 가고, 끝난 뒤 이 자리에 선다.
		const bool bKeepWalking = Zombie.IsThrowingWhileMoving();
		const float Time = Now(Controller);
		if (!Data.bSeekingThrowPosition)
		{
			if (!bKeepWalking) StopOwnMove(&Controller, Data);
			Data.bSeekingThrowPosition = true;
			Data.NextMoveRequestTime = 0.0f;
			Data.ConsecutiveMoveFailures = 0;
			Data.NextClearThrowCheckTime = 0.0f;
			Data.ThrowProgressTime = Time;
		}
		// 지금 자리 조준선(선 추적 2번)은 짧은 간격으로만 다시 본다.
		if (Time >= Data.NextClearThrowCheckTime)
		{
			Data.NextClearThrowCheckTime = Time + ThrowLineCheckInterval;
			Data.bClearThrowHere = Zombie.CanThrowFrom(&Target, Zombie.GetActorLocation());
		}
		// 던지는 중에는 몸 방향을 공격이 정하므로 제자리에서 돌지 않는다.
		if (Data.bClearThrowHere)
		{
			Data.ThrowProgressTime = Time;
			if (bKeepWalking) return true;
			StopOwnMove(&Controller, Data);
			if (!Zombie.IsAttacking()) Zombie.TurnInPlaceStep(Target.GetActorLocation() - Zombie.GetActorLocation(), DeltaTime);
			return true;
		}

		const EMoveStatus Status = UpdateMove(Controller, Data);
		const bool bMoving = Status == EMoveStatus::Pending;
		// 던지는 중(걸으며 던지기 포함)이나 던질 자리로 가는 중에는 포기하지 않는다.
		if (!bMoving && !Zombie.IsAttacking() && Time - Data.ThrowProgressTime >= Zombie.GetStats().ThrowPositionGiveUpSeconds)
		{
			StopOwnMove(&Controller, Data);
			Controller.PauseThrowPositioning(Time + Zombie.GetStats().ThrowPositionRetrySeconds);
			return false;
		}
		if (!bMoving && !Zombie.IsAttacking())
		{
			Zombie.TurnInPlaceStep(Target.GetActorLocation() - Zombie.GetActorLocation(), DeltaTime);
		}
		if (Time < Data.NextMoveRequestTime) return true;
		Data.NextMoveRequestTime = Time + ThrowClearanceCheckInterval;
		const FVector BodyOffset = Zombie.GetActorLocation() - Zombie.GetNavAgentLocation();
		if (bMoving && Zombie.CanThrowFrom(&Target, Data.Goal + BodyOffset)) return true;
		StopOwnMove(&Controller, Data);
		if (FindClearThrowPosition(Controller, Zombie, Target, Data.Goal))
		{
			const auto Result = Controller.MoveToLocation(Data.Goal, ThrowOrbitAcceptance,
				false, true, false, false, {}, false);
			HandleMoveRequest(Controller, Data, Result, Time);
			if (Result == EPathFollowingRequestResult::RequestSuccessful) Data.ThrowProgressTime = Time;
		}
		return true;
	}

	/**
	 * 지금 도는 방향으로 다음 자리를 고른다. 그 방향이 벽·낭떠러지·가림으로 막혔으면 방향을 뒤집어 반대쪽으로 돈다. 양쪽 다 막혔으면 false.
	 * 도는 방향은 컨트롤러가 기억한다(추적 태스크 데이터는 던질 때마다 공격 상태를 다녀오며 초기화된다).
	 */
	bool PickThrowOrbitGoal(APDZombieController& Controller, const APDZombie& Zombie, const AActor& Target, FVector& OutGoal)
	{
		const bool bReversed = Controller.IsThrowOrbitReversed();
		if (FindThrowOrbitGoal(Controller, Zombie, Target, bReversed, OutGoal)) return true;
		if (!FindThrowOrbitGoal(Controller, Zombie, Target, !bReversed, OutGoal)) return false;
		Controller.SetThrowOrbitReversed(!bReversed);
		return true;
	}

	/**
	 * 숨어 기다리기(컨트롤러 포위 상태 Hiding)의 한 틱. 숨을 자리로 가서 기다리며 길이 생기면 뛰쳐나가고,
	 * 자리가 표적에게 보이게 되거나 숨은 채 맞으면 다시 고른다. 기다리는 시간이 끝나면 흥미를 잃는다(파견 개체는 계속 기다림).
	 */
	EStateTreeRunStatus TickHide(APDZombieController& Controller, APDZombie& Zombie, AActor& Target, FPDZombieMoveData& Data)
	{
		const float Time = Now(Controller);
		if (!Controller.IsDispatched() && Time >= Controller.GetHideEndTime())
		{
			StopOwnMove(&Controller, Data);
			ResetMove(Data);
			Controller.FinishBlockedChase(Target);
			return EStateTreeRunStatus::Succeeded;
		}
		if (Time >= Data.NextPathCheckTime)
		{
			Data.NextPathCheckTime = Time + Zombie.GetStats().HidePathCheckSeconds;
			if (HasFullPath(Zombie, Target))
			{
				StopOwnMove(&Controller, Data);
				ResetMove(Data);
				Data.GoalActor = &Target;
				Controller.BeginPounce();
				return EStateTreeRunStatus::Running;
			}
		}
		UPDZombieSubsystem* Crowd = UPDZombieSubsystem::Get(&Zombie);
		const bool bCompromised = Controller.ConsumeHideCompromised();
		if (Data.bHasGoal && Time >= Data.NextHidePickTime && (bCompromised || Time >= Data.NextCoverCheckTime))
		{
			Data.NextCoverCheckTime = Time + Zombie.GetStats().HideCoverCheckSeconds;
			if (bCompromised || !Crowd || !Crowd->IsHidePointValid(Zombie, Target, Data.Goal))
			{
				StopOwnMove(&Controller, Data);
				Data.bHasGoal = false;
			}
		}
		if (!Data.bHasGoal)
		{
			if (Time < Data.NextHidePickTime) return EStateTreeRunStatus::Running;
			Data.NextHidePickTime = Time + Zombie.GetStats().HideRepickSeconds;
			Data.ConsecutiveMoveFailures = 0;
			Data.NextMoveRequestTime = 0.0f;
			Data.bHasGoal = Crowd && Crowd->FindHidePoint(Zombie, Target, Zombie.GetStats().HideSearchRadius, Data.Goal);
			if (!Data.bHasGoal)
			{
				// 숨을 곳이 없으면 포위를 접는다. 표적이 보이면 평소처럼 쫓고(막히면 올려다보며 위협), 안 보이면 수색한다.
				ResetMove(Data);
				Data.GoalActor = &Target;
				Controller.EndSiege();
				Controller.RefreshDecision();
			}
			return EStateTreeRunStatus::Running;
		}
		if (!MoveToward(Controller, Data, Data.Goal, HidePointAcceptance, true) && Data.ConsecutiveMoveFailures >= MaxMoveFailures)
		{
			StopOwnMove(&Controller, Data);
			Data.bHasGoal = false;
		}
		return EStateTreeRunStatus::Running;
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
	const UPDZombieStatsData& Stats = Controller->GetZombie()->GetStats();
	PDZombieTaskRules::StartWait(Data, PDZombieTaskRules::Now(*Controller),
		FMath::FRandRange(Stats.MinWanderWaitSeconds, FMath::Max(Stats.MinWanderWaitSeconds, Stats.MaxWanderWaitSeconds)));
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPDZombieIdleTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APDZombieController* Controller = Data.Controller.Get();
	APDZombie* Zombie = IsValid(Controller) ? Controller->GetZombie() : nullptr;
	if (!Zombie) return EStateTreeRunStatus::Failed;
	const float Time = PDZombieTaskRules::Now(*Controller);
	const UPDZombieStatsData& Stats = Zombie->GetStats();
	const float WaitSeconds = FMath::FRandRange(Stats.MinWanderWaitSeconds,
		FMath::Max(Stats.MinWanderWaitSeconds, Stats.MaxWanderWaitSeconds));

	if (Data.bWaiting)
	{
		if (Time < Data.PhaseEndTime) return EStateTreeRunStatus::Running;
		Data.bWaiting = false;
		Data.ConsecutiveMoveFailures = 0;
		Data.bHasGoal = PDZombieTaskRules::PickRandomPoint(Controller->GetWorld(), Zombie->GetHomeLocation(),
			Stats.WanderRadius, Data.Goal);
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
		// 회전 동작이 있으면 그 동작으로 발을 떼고 딛으며 돌고, 각도가 작거나 동작이 없으면 일정 속도로 돈다.
		if (Zombie->IsTurning()) return EStateTreeRunStatus::Running;
		if (Zombie->GetYawDeltaTo(Data.TurnDirection) > Zombie->GetTurnInPlaceMinAngle() && Zombie->StartTurn(Data.TurnDirection))
		{
			return EStateTreeRunStatus::Running;
		}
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
		const UPDZombieStatsData& Stats = Zombie->GetStats();
		const float Scale = Controller->IsLoudNoise() ? Stats.LoudNoiseScale : 1.0f;
		Data.bSearching = true;
		Data.bHasGoal = false;
		Data.ConsecutiveMoveFailures = 0;
		Data.SweepOrigin = Zombie->GetNavAgentLocation();
		Data.CurrentSweepRadius = Stats.InvestigateSweepRadius * Scale;
		Data.PhaseEndTime = Time + Stats.InvestigateLookSeconds * Scale;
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
	// 걷는 투척 좀비는 멈추지 않고 걸으며 던진다. 이동은 아래 돌기·추적이 그대로 이어 간다.
	// 선 추적이 드는 판정(근접 시작·던지기 시작)은 한 틱에 한 번만 하고 아래에서 다시 쓴다.
	const bool bCanThrow = Zombie->GetStats().bCanThrow;
	const bool bCanMelee = Zombie->CanStartAttack(Target);
	const bool bCanThrowNow = !bCanMelee && bCanThrow && Zombie->CanStartThrow(Target);
	// 공격할 수 있는 곳까지 왔으면 지난 부분 경로 기록은 낡았다(이 뒤 시야를 잃어도 포위로 가지 않게).
	if (bCanMelee) Controller->SetChasePathPartial(false);
	const bool bThrowWhileMoving = bCanThrowNow && Zombie->ShouldThrowWhileMoving() && Zombie->StartThrow(Target, true);
	if (!bThrowWhileMoving && (bCanMelee || bCanThrowNow))
	{
		Controller->RefreshDecision();
		return EStateTreeRunStatus::Running;
	}
	const float TickTime = PDZombieTaskRules::Now(*Controller);
	// 높은 표적을 지금 자리에서 던질 수 있는지(선 추적 2번)는 짧은 간격으로만 다시 본다.
	bool bHoldToThrow = false;
	if (bCanThrow && Target->GetActorLocation().Z > Zombie->GetActorLocation().Z)
	{
		if (TickTime >= Data.NextHoldCheckTime)
		{
			Data.NextHoldCheckTime = TickTime + PDZombieTaskRules::ThrowLineCheckInterval;
			Data.bHoldToThrow = Zombie->ShouldHoldToThrow(Target);
		}
		bHoldToThrow = Data.bHoldToThrow;
	}
	// Circle an unreachable elevated target in the same direction between throws.
	if (bHoldToThrow)
	{
		const float HoldTime = TickTime;
		if (HoldTime >= Data.NextPathCheckTime)
		{
			Data.NextPathCheckTime = HoldTime + Zombie->GetStats().HidePathCheckSeconds;
			Data.bThrowTargetReachable = PDZombieTaskRules::HasFullPath(*Zombie, *Target);
		}
		if (!Data.bThrowTargetReachable)
		{
			if (!Data.bWaiting)
			{
				PDZombieTaskRules::StopOwnMove(Controller, Data);
				Data.bWaiting = true;
				Data.bHasGoal = false;
				Data.NextMoveRequestTime = 0.0f;
			}
			Data.HoldUntil = 0.0f;
			auto RequestOrbitMove = [&]()
			{
				const auto Result = Controller->MoveToLocation(Data.Goal, PDZombieTaskRules::ThrowOrbitAcceptance,
					false, true, false, false, {}, false);
				PDZombieTaskRules::HandleMoveRequest(*Controller, Data, Result, HoldTime);
			};
			// 갈 방향과 몸 방향이 많이 다르면(던지느라 표적을 보고 섰을 때, 벽에서 방향을 뒤집을 때) 제자리에서 먼저 돌아선 뒤 걷는다.
			// 바로 걸으면 몸이 도는 동안 옆으로 미끄러지며 출발한다. bHasGoal은 '자리를 잡았고 돌아서는 중'이다.
			if (Data.bHasGoal)
			{
				// 던지는 중에는 제자리에서 돌지 않는다(몸 방향은 공격이 정함). 던지기가 끝나면 돌아선다.
				if (Zombie->IsAttacking()) return EStateTreeRunStatus::Running;
				const FVector WalkDirection = Data.Goal - Zombie->GetNavAgentLocation();
				// 크게 돌 때는 회전 동작으로 발을 떼고 딛으며 돈다. 남은 작은 각도나 동작이 없을 때는 일정 속도로 돈다.
				if (Zombie->IsTurning()) return EStateTreeRunStatus::Running;
				if (!Zombie->StartTurn(WalkDirection)) Zombie->TurnInPlaceStep(WalkDirection, DeltaTime);
				// 거의 다 돌아선 뒤에 출발한다. 덜 돈 채 걸으면 남은 각도를 이동 회전(빠름)이 한 번에 채워 몸이 휙 돈다.
				if (Zombie->GetYawDeltaTo(WalkDirection) > Zombie->GetStats().ThrowOrbitStartAngle) return EStateTreeRunStatus::Running;
				Data.bHasGoal = false;
				RequestOrbitMove();
				return EStateTreeRunStatus::Running;
			}
			const bool bMoving = PDZombieTaskRules::UpdateMove(*Controller, Data) == PDZombieTaskRules::EMoveStatus::Pending;
			const bool bNearGoal = bMoving && PDZombieTaskRules::IsNearGoal(*Zombie, Data.Goal, PDZombieTaskRules::ThrowOrbitLead, true);
			if ((!bMoving || bNearGoal) && HoldTime >= Data.NextMoveRequestTime)
			{
				Data.NextMoveRequestTime = HoldTime + PDZombieTaskRules::ChaseRequestInterval;
				if (PDZombieTaskRules::PickThrowOrbitGoal(*Controller, *Zombie, *Target, Data.Goal))
				{
					// 걸으며 던지는 중에는 몸이 표적 쪽으로 돌아 있어도 멈춰 돌지 않고 그대로 이어 걷는다.
					if (!Zombie->IsThrowingWhileMoving() &&
						Zombie->GetYawDeltaTo(Data.Goal - Zombie->GetNavAgentLocation()) > Zombie->GetTurnInPlaceMinAngle())
					{
						PDZombieTaskRules::StopOwnMove(Controller, Data);
						Data.bHasGoal = true;
					}
					else
					{
						RequestOrbitMove();
					}
				}
			}
			// 양쪽 다 갈 곳이 없으면 그 자리에서 표적을 향해 선다.
			if (!Data.MoveRequestID.IsValid() && !Data.bHasGoal && !Zombie->IsAttacking())
				Zombie->TurnInPlaceStep(Target->GetActorLocation() - Zombie->GetActorLocation(), DeltaTime);
			return EStateTreeRunStatus::Running;
		}
	}
	if (Data.bWaiting)
	{
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		PDZombieTaskRules::ResetMove(Data);
		Data.GoalActor = Target;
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
	// 던질 자리를 못 찾아 던지기를 잠시 접었으면(컨트롤러 대기) 그동안은 아래 평소 추적을 한다. 던질 수 있게 되면 위에서 바로 던진다.
	if (bCanThrow && !Controller->IsThrowPositioningPaused() && Zombie->IsInThrowRange(Target, Zombie->GetActorLocation()) &&
		PDZombieTaskRules::TickThrowPosition(*Controller, *Zombie, *Target, Data, DeltaTime))
	{
		return EStateTreeRunStatus::Running;
	}
	if (Data.bSeekingThrowPosition)
	{
		PDZombieTaskRules::StopOwnMove(Controller, Data);
		PDZombieTaskRules::ResetMove(Data);
		Data.GoalActor = Target;
	}
	// 못 닿는 표적을 숨어 기다리는 중이면 아래 추적 대신 숨을 자리로 가서 기다린다.
	if (Controller->IsHiding()) return PDZombieTaskRules::TickHide(*Controller, *Zombie, *Target, Data);
	// 여러 마리가 같은 표적을 쫓으면 멀리서는 표적 앞쪽 반원에서 나눠 받은 자리로 다가가 한 줄로 몰리지 않게 한다.
	// 뒤쪽은 비워 퇴로를 남긴다. 자리는 공격 시작 거리 안쪽이라 도착하면 그 자리에서 공격하고, 가까워지면 아래 직접 추적으로 붙는다.
	FVector ApproachPoint;
	UPDZombieSubsystem* Crowd = UPDZombieSubsystem::Get(Zombie);
	if (!Data.bApproachBlocked && Crowd)
	{
		// 성능: 접근 자리 계산(같은 표적을 쫓는 좀비를 모두 훑어 정렬)은 요청 간격마다 한 번만 한다.
		// 그 사이에는 지난 계산의 방식을 이어 간다: 접근 자리로 가는 중이면 그대로 가고, 자리가 없었으면 아래 직접 추적.
		const float ApproachTime = PDZombieTaskRules::Now(*Controller);
		if (ApproachTime >= Data.NextApproachTime)
		{
			Data.NextApproachTime = ApproachTime + PDZombieTaskRules::ChaseRequestInterval;
			Data.bApproaching = Crowd->GetApproachPoint(*Zombie, *Target, ApproachPoint);
			if (Data.bApproaching)
			{
				const auto Result = Controller->MoveToLocation(ApproachPoint, PDZombieTaskRules::ApproachAcceptance, true, true, true, true, {}, true);
				const UPathFollowingComponent* PathFollowing = Controller->GetPathFollowingComponent();
				const bool bPartial = Result == EPathFollowingRequestResult::RequestSuccessful && PathFollowing && PathFollowing->HasPartialPath();
				if (Result != EPathFollowingRequestResult::Failed && !bPartial)
				{
					Data.MoveRequestID = Result == EPathFollowingRequestResult::RequestSuccessful ? Controller->GetCurrentMoveRequestID() : FAIRequestID();
					// 표적 앞 접근 자리까지 길이 끝까지 이어진다. 지난 직접 추적의 부분 경로 기록은 낡았다.
					Controller->SetChasePathPartial(false);
					return EStateTreeRunStatus::Running;
				}
				Data.bApproaching = false;
				// 자리로 갈 길이 없거나 자리가 닿지 않는 곳(지붕 위 등, 부분 경로)이면 아래 직접 추적으로 바꿔 막힘을 판정한다.
				if (bPartial)
				{
					PDZombieTaskRules::StopOwnMove(Controller, Data);
					Data.bApproachBlocked = true;
				}
			}
		}
		else if (Data.bApproaching)
		{
			return EStateTreeRunStatus::Running;
		}
	}
	// MoveToActor는 진행 중에 움직이는 표적을 따라 경로를 갱신한다. 끝난 뒤 표적이 멀어지면 다시 요청한다.
	const auto MoveStatus = PDZombieTaskRules::UpdateMove(*Controller, Data);
	if (MoveStatus == PDZombieTaskRules::EMoveStatus::Pending) return EStateTreeRunStatus::Running;
	const float Time = PDZombieTaskRules::Now(*Controller);
	const FVector TargetLocation = Target->GetActorLocation();
	if (!TargetLocation.Equals(Data.Goal, PDZombieTaskRules::ChaseGoalChangeTolerance))
	{
		Data.ConsecutiveMoveFailures = 0;
		Data.bApproachBlocked = false;
	}
	else if (MoveStatus == PDZombieTaskRules::EMoveStatus::Finished)
	{
		// 끝까지 갔는데 공격할 수 없다(닿지 않는 곳). 군중에 끼어 멈춘 것(Blocked)은 세지 않는다: 무리 뒤에 막힌 좀비가 서 있는 표적을 못 닿는다고 보지 않게.
		++Data.ConsecutiveMoveFailures;
	}
	if (Data.ConsecutiveMoveFailures >= PDZombieTaskRules::MaxMoveFailures)
	{
		// 길이 없어 닿지 못하는 표적(지붕 위 등): 아래에서 쳐다보며 서 있지 않고, 표적에게서 안 보이는 자리가 있으면 거기 숨어 기다린다.
		FVector HidePoint;
		if (!bCanThrow && Data.HoldUntil <= 0.0f && Zombie->GetStats().bHideWhenUnreachable && Crowd &&
			Crowd->FindHidePoint(*Zombie, *Target, Zombie->GetStats().HideSearchRadius, HidePoint))
		{
			PDZombieTaskRules::StopOwnMove(Controller, Data);
			PDZombieTaskRules::ResetMove(Data);
			Data.GoalActor = Target;
			Data.Goal = HidePoint;
			Data.bHasGoal = true;
			Data.NextHidePickTime = Time + Zombie->GetStats().HideRepickSeconds;
			Data.NextPathCheckTime = Time + Zombie->GetStats().HidePathCheckSeconds;
			Controller->BeginSiege(*Target);
			return EStateTreeRunStatus::Running;
		}
		// 파견 개체는 포기하지 않는다: 실패 횟수를 지우고 잠시 뒤 다시 길을 찾는다(표적이 움직이면 그쪽으로).
		if (Controller->IsDispatched())
		{
			Data.ConsecutiveMoveFailures = 0;
			Data.bApproachBlocked = false;
			Data.NextMoveRequestTime = Time + PDZombieTaskRules::MoveRetrySeconds;
			return EStateTreeRunStatus::Running;
		}
		// 길이 없어 닿지 못하는 표적(지붕 위 등): 가장 가까운 곳에 멈춰 표적 쪽으로 돌아서 잠시 위협한 뒤 흥미를 잃는다.
		// 그동안 표적이 움직이면 위에서 실패 횟수가 초기화되어 다시 쫓는다.
		if (Zombie->GetUnreachableTauntSeconds() > 0.0f)
		{
			if (Data.HoldUntil <= 0.0f)
			{
				PDZombieTaskRules::StopOwnMove(Controller, Data);
				Data.HoldUntil = Time + Zombie->GetUnreachableTauntSeconds();
			}
			if (Time < Data.HoldUntil)
			{
				Zombie->TurnInPlaceStep(TargetLocation - Zombie->GetActorLocation(), DeltaTime);
				return EStateTreeRunStatus::Running;
			}
		}
		Data.HoldUntil = 0.0f;
		Controller->FinishBlockedChase(*Target);
		return EStateTreeRunStatus::Succeeded;
	}
	Data.HoldUntil = 0.0f;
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
		// 표적까지 길이 끝까지 이어지는지 컨트롤러에 알린다(부분 경로인 채로 시야를 잃으면 수색 대신 숨는다).
		if (Result == EPathFollowingRequestResult::RequestSuccessful)
		{
			const UPathFollowingComponent* PathFollowing = Controller->GetPathFollowingComponent();
			Controller->SetChasePathPartial(PathFollowing && PathFollowing->HasPartialPath());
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
	if (Zombie->IsAttacking() || Zombie->StartAttack(Controller->GetTarget()) || Zombie->StartThrow(Controller->GetTarget()))
	{
		// 근접 공격이 닿는 곳까지 왔다. 지난 부분 경로 기록은 낡았다(이 뒤 시야를 잃어도 포위로 가지 않게).
		if (!Zombie->GetAttackState().bThrow) Controller->SetChasePathPartial(false);
		return Tick(Context, 0.0f);
	}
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
	if (Zombie->GetAttackState().Phase != EPDZombieAttackPhase::Windup || Zombie->GetAttackState().bThrow)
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
		Data.PhaseEndTime = Time + Zombie->GetStats().SearchSeconds;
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
			Zombie->GetStats().SearchRadius, Data.Goal);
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
		Data.NextMoveRequestTime = PDZombieTaskRules::Now(*Controller) + Zombie->GetStats().ReturnRetrySeconds;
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
