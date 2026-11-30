#include "PDRangedTactic_Patrol.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"
#include "Components/SplineComponent.h"
#include "NavigationSystem.h"

UPDRangedTactic_Patrol::UPDRangedTactic_Patrol()
{
	Inertia = 0.05f;
	CommitSeconds = FVector2D(0.5, 1.0);
}

float UPDRangedTactic_Patrol::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	// 아는 위협이 없으면 순찰로 돌아간다. 경계가 남아 있으면 총을 든 채 걷는다(Begin).
	return !S.bHasThreat ? 0.3f : 0.0f;
}

void UPDRangedTactic_Patrol::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body) return;
	AI->LookAlongMovement();
	AI->SetFireOrder(FPDRangedFireOrder::Hold());
	Body->SetCombatAiming(AI->GetSituation().AlertLevel >= CautiousAlertLevel);
	Body->SetCrouchStance(false);
	ConsecutiveFailures = 0;
	WaitRemaining = 0.0f;
	MoveId = FAIRequestID::InvalidRequest;

	AActor* Route = Body->GetPatrolRoute();
	USplineComponent* RouteSpline = IsValid(Route) ? Route->FindComponentByClass<USplineComponent>() : nullptr;
	bWandering = !IsValid(RouteSpline) || RouteSpline->GetNumberOfSplinePoints() < 2;
	Spline = bWandering ? nullptr : RouteSpline;
	if (bWandering)
	{
		// 경로가 없는 적은 배치 위치 주변에서 쉬고 이동하기를 반복한다. 교전 뒤 돌아올 때는 바로 걷기 시작한다.
		StartWait(*AI, FMath::FRandRange(0.3f, 1.5f));
		return;
	}
	// 가장 가까운 점부터 이어서 돈다.
	float NearestDistance = TNumericLimits<float>::Max();
	for (int32 Index = 0; Index < RouteSpline->GetNumberOfSplinePoints(); ++Index)
	{
		const float Distance = FVector::DistSquared2D(Body->GetActorLocation(), RouteSpline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World));
		if (Distance < NearestDistance) { NearestDistance = Distance; PointIndex = Index; }
	}
	if (NearestDistance <= FMath::Square(AcceptanceRadius)) AdvancePoint(RouteSpline->GetNumberOfSplinePoints());
	RequestPointMove(*AI);
}

EPDAIOptionStatus UPDRangedTactic_Patrol::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body) return EPDAIOptionStatus::Finished;
	if (WaitRemaining > 0.0f)
	{
		WaitRemaining -= DeltaSeconds;
		if (WaitRemaining > 0.0f) return EPDAIOptionStatus::Running;
		AI->EndHeadScan();
		AI->LookAlongMovement();
		if (bWandering) RequestWanderMove(*AI, *Body);
		else { AdvancePoint(Spline.IsValid() ? Spline->GetNumberOfSplinePoints() : 0); RequestPointMove(*AI); }
		return EPDAIOptionStatus::Running;
	}
	if (AI->IsMoveActive(MoveId)) return EPDAIOptionStatus::Running;

	// 이동이 끝났다. 스플라인 점과 캡슐 중심의 높이가 달라도 수평 거리로 도착을 인정한다.
	const bool bArrived = FVector::DistSquared2D(Body->GetActorLocation(), GoalLocation) <= FMath::Square(AcceptanceRadius * 1.5f);
	if (bWandering)
	{
		StartWait(*AI, RandomIn(WanderWaitSeconds));
		return EPDAIOptionStatus::Running;
	}
	const int32 PointCount = Spline.IsValid() ? Spline->GetNumberOfSplinePoints() : 0;
	if (PointCount < 2) return EPDAIOptionStatus::Finished;
	if (!bArrived && ++ConsecutiveFailures >= PointCount) return EPDAIOptionStatus::Finished;
	if (bArrived) ConsecutiveFailures = 0;
	const bool bEndpoint = !Spline->IsClosedLoop() && (PointIndex == 0 || PointIndex == PointCount - 1);
	if (bArrived && bEndpoint)
	{
		StartWait(*AI, RandomIn(EndpointWaitSeconds));
		return EPDAIOptionStatus::Running;
	}
	if (bArrived && FMath::FRand() < (IsCautious(*AI) ? CautiousPauseChance : MidpointPauseChance))
	{
		StartWait(*AI, FMath::FRandRange(0.6f, 1.8f));
		return EPDAIOptionStatus::Running;
	}
	AdvancePoint(PointCount);
	RequestPointMove(*AI);
	return EPDAIOptionStatus::Running;
}

void UPDRangedTactic_Patrol::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain))
	{
		AI->EndHeadScan();
		StopOwnMove(*AI, MoveId);
	}
	Spline.Reset();
}

void UPDRangedTactic_Patrol::AdvancePoint(const int32 PointCount)
{
	if (PointCount < 2) return;
	if (Spline.IsValid() && Spline->IsClosedLoop())
	{
		PointIndex = (PointIndex + 1) % PointCount;
		return;
	}
	if (PointIndex + Direction >= PointCount || PointIndex + Direction < 0) Direction *= -1;
	PointIndex = FMath::Clamp(PointIndex + Direction, 0, PointCount - 1);
}

bool UPDRangedTactic_Patrol::RequestPointMove(APDRangedEnemyController& AI)
{
	USplineComponent* RouteSpline = Spline.Get();
	if (!RouteSpline) return false;
	const int32 PointCount = RouteSpline->GetNumberOfSplinePoints();
	for (int32 Attempt = 0; Attempt < PointCount; ++Attempt)
	{
		GoalLocation = RouteSpline->GetLocationAtSplinePoint(PointIndex, ESplineCoordinateSpace::World);
		MoveId = AI.MoveToPoint(GoalLocation, AcceptanceRadius, EPDRangedMovePace::Walk);
		if (MoveId.IsValid()) { Detail = FString::Printf(TEXT("point %d"), PointIndex); return true; }
		AdvancePoint(PointCount);
	}
	Detail = TEXT("no route");
	return false;
}

bool UPDRangedTactic_Patrol::RequestWanderMove(APDRangedEnemyController& AI, const APDRangedEnemy& Body)
{
	const UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Body.GetWorld());
	if (Navigation)
	{
		const float Radius = FMath::Max(WanderRadius, 100.0f);
		const float MinimumDistance = FMath::Min(FMath::Max(MinWanderDistance, AcceptanceRadius * 2.0f), Radius * 0.75f);
		for (int32 Attempt = 0; Attempt < 6; ++Attempt)
		{
			FNavLocation Candidate;
			if (!Navigation->GetRandomReachablePointInRadius(Body.GetPatrolOrigin(), Radius, Candidate)
				|| FVector::DistSquared2D(Body.GetActorLocation(), Candidate.Location) < FMath::Square(MinimumDistance)) continue;
			GoalLocation = Candidate.Location;
			MoveId = AI.MoveToPoint(GoalLocation, AcceptanceRadius, EPDRangedMovePace::Walk);
			if (MoveId.IsValid()) { Detail = TEXT("wander"); return true; }
		}
	}
	StartWait(AI, RandomIn(WanderWaitSeconds));
	return false;
}

bool UPDRangedTactic_Patrol::IsCautious(const APDRangedEnemyController& AI) const
{
	return AI.GetSituation().AlertLevel >= CautiousAlertLevel;
}

void UPDRangedTactic_Patrol::StartWait(APDRangedEnemyController& AI, const float Seconds)
{
	StopOwnMove(AI, MoveId);
	WaitRemaining = FMath::Max(0.05f, Seconds);
	const FPDRangedSituation& S = AI.GetSituation();
	// 경계가 남아 있으면 마지막으로 무언가 있던 쪽을 돌아본다(바로 잊지 않는다).
	if (IsCautious(AI) && S.bHasAlarm && S.SinceAlarm < LookBackSeconds)
	{
		AI.LookAtPoint(S.LastAlarmLocation + FVector(0.0f, 0.0f, 60.0f));
		AI.BeginHeadScan(30.0f);
		Detail = TEXT("look back");
		return;
	}
	AI.BeginHeadScan(45.0f);
	Detail = TEXT("look around");
}
