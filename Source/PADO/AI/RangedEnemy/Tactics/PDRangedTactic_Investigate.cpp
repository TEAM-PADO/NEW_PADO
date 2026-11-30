#include "PDRangedTactic_Investigate.h"

#include "PADO/AI/Components/PDAISearchSweepComponent.h"
#include "PADO/AI/Components/PDAIThreatMemoryComponent.h"
#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"
#include "NavigationSystem.h"

namespace
{
	/** 한 번의 이동이 이 시간을 넘으면 도착한 것으로 친다(막혔을 때). */
	constexpr float MoveTimeoutSeconds = 8.0f;
	/** 겨누는 높이: 서 있는 사람의 가슴. */
	const FVector ChestOffset(0.0f, 0.0f, 90.0f);
}

UPDRangedTactic_Investigate::UPDRangedTactic_Investigate()
{
	Inertia = 0.15f;
	CommitSeconds = FVector2D(1.5, 3.0);
	CooldownSeconds = FVector2D(1.0, 2.0);
}

float UPDRangedTactic_Investigate::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	if (!S.bHasThreat || S.bThreatSpotted || S.ThreatState == EPDAIThreatState::Suspected || S.ThreatConfidence < MinConfidence) return 0.0f;
	float Score = BaseScore + 0.15f * S.ThreatConfidence;
	// 막 들은 소리면 먼저 멈춰 듣는다. 다쳤거나 맞고 있으면 나서지 않는다.
	if (S.SinceThreatInfo < 1.5f) Score *= 0.6f;
	if (S.HealthRatio < 0.35f) Score *= 0.5f;
	if (S.IsUnderFire(2.0f)) Score *= 0.4f;
	// 나를 쏜 적이 있거나 교전 중 사라진 위협 쪽으로 열린 땅을 걸어가지 않는다. 엄폐를 끼고 다가가기가 먼저다.
	if (S.bThreatHasAttacked && S.SinceThreatAttacked < FoughtThreatSeconds) Score *= AttackedThreatScale;
	else if (S.bThreatEverSeen && S.SinceThreatSeen < FoughtThreatSeconds) Score *= SeenThreatScale;
	// 경계가 낮을 때 한 번 들은 발소리 같은 약한 단서로는 잘 나서지 않는다(멈춰 듣기·기다리기가 이기기 쉽다).
	const bool bWeakNoise = S.ThreatSource == EPDAIThreatInfoSource::Hearing && !S.bThreatNoiseIsGunshot
		&& S.ThreatHeardCount <= 1 && S.AlertLevel < 0.6f;
	if (bWeakNoise) Score *= SingleNoiseScale;
	return Score;
}

void UPDRangedTactic_Investigate::AimAt(APDRangedEnemyController& AI, const FVector& Point, const bool bScan)
{
	AI.LookAtPoint(Point);
	AI.SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, Point));
	if (bScan) AI.BeginHeadScan(20.0f);
	else AI.EndHeadScan();
}

void UPDRangedTactic_Investigate::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	MoveFailures = 0;
	Steps = 0;
	bDirect = false;
	MoveId = FAIRequestID::InvalidRequest;
	HidingSpots.Reset();
	SpotIndex = 0;
	if (!AI || !Body) return;
	const FPDRangedSituation& S = AI->GetSituation();
	Threat = S.Threat;
	GoalEstimate = S.ThreatLocation;
	// 위협 쪽으로 다가가는 중임을 동료에게 보인다(동료가 그 자리에 제압 사격을 하거나 다른 쪽으로 돌 수 있게).
	AI->SetSquadRole(EPDRangedSquadRole::Advance, S.Threat.Get(), GoalEstimate);
	Body->SetCrouchStance(false);
	Body->SetCombatAiming(S.AlertLevel >= 0.4f);
	// 총을 든 채 추정 위치 쪽을 겨누며 간다. 그 근처에 나타나면 바로 쏜다.
	AimAt(*AI, GoalEstimate + FVector(0.0f, 0.0f, 50.0f), false);
	StartApproach(*AI, *Body);
}

void UPDRangedTactic_Investigate::StartApproach(APDRangedEnemyController& AI, APDRangedEnemy& Body)
{
	const FPDRangedSituation& S = AI.GetSituation();
	if (FVector::DistSquared2D(Body.GetActorLocation(), GoalEstimate) <= FMath::Square(CloseEnoughDistance))
	{
		StartSearch(AI, Body);
		return;
	}
	if (Steps < MaxSteps)
	{
		// 추정 위치가 보이면서 더 가까운 지점(가는 길이 덜 드러나는 곳)으로 한 단계 옮긴다.
		PDRangedPositionQuery::FRequest Request = MakeRequest(Body, S, PDRangedPositionQuery::EGoal::SeeThreat);
		Request.ThreatEye = GoalEstimate + FVector(0.0f, 0.0f, 70.0f);
		Request.MinDistance = 200.0f;
		Request.MaxDistance = StepDistance;
		Request.Samples = 14;
		Request.bAvoidApproach = false;
		Request.DistanceChangeMax = -MinStepGain;
		Request.ExposurePenalty = 0.4f;
		PDRangedPositionQuery::FResult Result;
		if (PDRangedPositionQuery::Find(Request, Result))
		{
			++Steps;
			bDirect = false;
			Goal = Result.Location;
			Phase = EPhase::Approach;
			PhaseElapsed = 0.0f;
			MoveId = AI.MoveToPoint(Goal, 60.0f, EPDRangedMovePace::Walk);
			AimAt(AI, GoalEstimate + FVector(0.0f, 0.0f, 50.0f), false);
			Detail = FString::Printf(TEXT("approach %d"), Steps);
			return;
		}
	}
	// 볼 지점이 없다. 아직 한 걸음도 안 왔으면 오차 범위 안 한 곳으로 곧장 걸어가고, 이미 몇 단계 왔으면 여기서 수색한다.
	if (Steps == 0 && StartDirectApproach(AI, Body)) return;
	StartSearch(AI, Body);
}

bool UPDRangedTactic_Investigate::StartDirectApproach(APDRangedEnemyController& AI, const APDRangedEnemy& Body)
{
	const FPDRangedSituation& S = AI.GetSituation();
	const UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Body.GetWorld());
	if (!Navigation) return false;
	// 추정 위치 그 자체가 아니라 오차 범위 안의 한 곳으로 간다. 오차가 클수록 넓게 퍼진다.
	const float Spread = FMath::Clamp(S.ThreatError * 0.5f, 100.0f, 600.0f);
	bool bFound = false;
	for (int32 Attempt = 0; Attempt < 5 && !bFound; ++Attempt)
	{
		FNavLocation Candidate;
		if (Navigation->GetRandomReachablePointInRadius(GoalEstimate, Spread, Candidate))
		{
			Goal = Candidate.Location;
			bFound = true;
		}
	}
	FNavLocation Projected;
	if (!bFound && Navigation->ProjectPointToNavigation(GoalEstimate, Projected, FVector(200.0f, 200.0f, 300.0f)))
	{
		Goal = Projected.Location;
		bFound = true;
	}
	if (!bFound) return false;
	MoveId = AI.MoveToPoint(Goal, ArrivalRadius * 0.6f, EPDRangedMovePace::Walk);
	if (!MoveId.IsValid()) return false;
	bDirect = true;
	Phase = EPhase::Approach;
	PhaseElapsed = 0.0f;
	PhaseRemaining = RandomIn(MoveBurstSeconds);
	Detail = TEXT("approach");
	return true;
}

void UPDRangedTactic_Investigate::StartSearch(APDRangedEnemyController& AI, APDRangedEnemy& Body)
{
	const FPDRangedSituation& S = AI.GetSituation();
	StopOwnMove(AI, MoveId);
	SearchRemaining = RandomIn(SearchSeconds);
	const float Radius = FMath::Clamp(S.ThreatError, HidingSearchRadius.X, HidingSearchRadius.Y);
	PDRangedPositionQuery::FindHidingSpots(Body, GoalEstimate, Radius, HidingSpotCount, HidingSpots);
	SpotIndex = 0;
	Body.SetCombatAiming(true);
	if (NextSpot(AI, Body)) return;
	// 숨을 만한 곳이 없다(트인 곳). 주변을 돌아본다.
	Phase = EPhase::Sweep;
	PhaseElapsed = 0.0f;
	AI.GetSearchSweep()->BeginSearch(Body.GetNavAgentLocation());
	AI.LookAlongMovement();
	AI.BeginHeadScan(55.0f);
	AI.SetFireOrder(FPDRangedFireOrder::Engage(true));
	Detail = TEXT("search");
}

bool UPDRangedTactic_Investigate::NextSpot(APDRangedEnemyController& AI, const APDRangedEnemy& Body)
{
	while (SpotIndex < HidingSpots.Num())
	{
		CurrentSpot = HidingSpots[SpotIndex++];
		// 그 자리가 보이는(겨눌 수 있는) 곳을 그 자리 둘레에서 찾는다. 위협 본인의 몸은 선 검사에서 뺀다.
		PDRangedPositionQuery::FRequest Request;
		Request.Pawn = &Body;
		Request.Threat = Threat.Get();
		Request.ThreatEye = CurrentSpot + ChestOffset;
		Request.Goal = PDRangedPositionQuery::EGoal::SeeThreat;
		Request.Origin = CurrentSpot;
		Request.MinDistance = 150.0f;
		Request.MaxDistance = CheckDistance;
		Request.Samples = 10;
		Request.bAvoidApproach = false;
		PDRangedPositionQuery::FResult Result;
		if (!PDRangedPositionQuery::Find(Request, Result)) continue;
		MoveId = AI.MoveToPoint(Result.Location, 40.0f, EPDRangedMovePace::Walk);
		if (!MoveId.IsValid()) continue;
		Phase = EPhase::CheckMove;
		PhaseElapsed = 0.0f;
		AimAt(AI, CurrentSpot + ChestOffset, false);
		Detail = FString::Printf(TEXT("check spot %d/%d"), SpotIndex, HidingSpots.Num());
		return true;
	}
	return false;
}

EPDAIOptionStatus UPDRangedTactic_Investigate::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body) return EPDAIOptionStatus::Finished;
	const FPDRangedSituation& S = AI->GetSituation();
	PhaseElapsed += DeltaSeconds;
	// 수색을 마쳤다. 그 자리에는 없었으니 다른 단서가 없으면 곧 잊는다.
	auto FinishSearch = [this, AI]()
	{
		AI->GetThreatMemory()->MarkSearched(Threat.Get());
		return EPDAIOptionStatus::Finished;
	};
	switch (Phase)
	{
	case EPhase::Approach:
	{
		// 새 정보로 추정 위치가 크게 옮겨 가면 다시 다가간다.
		if (S.Threat == Threat && FVector::DistSquared2D(S.ThreatLocation, GoalEstimate) > FMath::Square(400.0f))
		{
			GoalEstimate = S.ThreatLocation;
			Steps = 0;
			AimAt(*AI, GoalEstimate + FVector(0.0f, 0.0f, 50.0f), false);
			StartApproach(*AI, *Body);
			break;
		}
		if (bDirect)
		{
			const bool bArrived = FVector::DistSquared2D(Body->GetActorLocation(), Goal) <= FMath::Square(ArrivalRadius);
			if (bArrived || MoveFailures >= 3) { StartSearch(*AI, *Body); break; }
			if (!AI->IsMoveActive(MoveId))
			{
				// 도착 전에 이동이 끝났다(막힘·경로 이탈). 몇 번 다시 시도하고, 안 되면 그 자리에서 수색한다.
				++MoveFailures;
				if (!StartDirectApproach(*AI, *Body)) StartSearch(*AI, *Body);
				break;
			}
			PhaseRemaining -= DeltaSeconds;
			if (PhaseRemaining > 0.0f) break;
			// 몇 걸음마다 멈춰 귀를 기울이고 살핀다.
			StopOwnMove(*AI, MoveId);
			Phase = EPhase::Look;
			PhaseElapsed = 0.0f;
			PhaseRemaining = RandomIn(PauseSeconds);
			AimAt(*AI, GoalEstimate + FVector(0.0f, 0.0f, 50.0f), true);
			Detail = TEXT("pause");
			break;
		}
		if (AI->IsMoveActive(MoveId) && PhaseElapsed < MoveTimeoutSeconds) break;
		// 볼 지점에 닿았다. 멈춰서 그 자리를 살핀다.
		StopOwnMove(*AI, MoveId);
		Phase = EPhase::Look;
		PhaseElapsed = 0.0f;
		PhaseRemaining = RandomIn(PauseSeconds);
		AimAt(*AI, GoalEstimate + FVector(0.0f, 0.0f, 50.0f), true);
		Detail = TEXT("look");
		break;
	}
	case EPhase::Look:
		PhaseRemaining -= DeltaSeconds;
		if (PhaseRemaining > 0.0f) break;
		AI->EndHeadScan();
		if (bDirect)
		{
			Phase = EPhase::Approach;
			PhaseElapsed = 0.0f;
			PhaseRemaining = RandomIn(MoveBurstSeconds);
			MoveId = AI->MoveToPoint(Goal, ArrivalRadius * 0.6f, EPDRangedMovePace::Walk);
			if (!MoveId.IsValid()) ++MoveFailures;
			Detail = TEXT("approach");
			break;
		}
		StartApproach(*AI, *Body);
		break;
	case EPhase::CheckMove:
		SearchRemaining -= DeltaSeconds;
		if (SearchRemaining <= 0.0f) return FinishSearch();
		if (AI->IsMoveActive(MoveId) && PhaseElapsed < MoveTimeoutSeconds) break;
		// 숨을 곳이 보이는 자리에 닿았다. 겨누고 살핀다(나타나면 사격 능력이 쏜다).
		Phase = EPhase::Inspect;
		PhaseElapsed = 0.0f;
		PhaseRemaining = RandomIn(InspectSeconds);
		AimAt(*AI, CurrentSpot + ChestOffset, true);
		Detail = FString::Printf(TEXT("inspect %d/%d"), SpotIndex, HidingSpots.Num());
		break;
	case EPhase::Inspect:
		SearchRemaining -= DeltaSeconds;
		PhaseRemaining -= DeltaSeconds;
		if (PhaseRemaining > 0.0f && SearchRemaining > 0.0f) break;
		AI->EndHeadScan();
		if (SearchRemaining > 0.0f && NextSpot(*AI, *Body)) break;
		return FinishSearch();
	case EPhase::Sweep:
		SearchRemaining -= DeltaSeconds;
		if (SearchRemaining <= 0.0f) return FinishSearch();
		break;
	}
	return EPDAIOptionStatus::Running;
}

void UPDRangedTactic_Investigate::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain))
	{
		StopOwnMove(*AI, MoveId);
		AI->GetSearchSweep()->EndSearch();
		AI->EndHeadScan();
		AI->ClearSquadRole();
	}
	Threat.Reset();
}
