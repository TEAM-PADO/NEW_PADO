#include "PDRangedTactic_Ambush.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"

UPDRangedTactic_Ambush::UPDRangedTactic_Ambush()
{
	Inertia = 0.1f;
	CommitSeconds = FVector2D(3.0, 5.0);
	// 한 번 기다렸다가 안 나오면 한동안은 확인하러 가는 쪽이 이기게 한다.
	CooldownSeconds = FVector2D(10.0, 18.0);
}

float UPDRangedTactic_Ambush::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	const APDRangedEnemy* Body = GetBody(Brain);
	if (!Body || !Body->UsesTacticalFireControl() || !S.bHasThreat || S.bThreatSpotted || S.ThreatState == EPDAIThreatState::Suspected) return 0.0f;
	if (S.ThreatConfidence < MinConfidence || S.SinceThreatInfo > FreshInfoSeconds || S.IsUnderFire(2.0f)) return 0.0f;
	if (S.ThreatDistance < ThreatDistanceRange.X || S.ThreatDistance > ThreatDistanceRange.Y) return 0.0f;
	float Score = BaseScore;
	if (S.bThreatNoiseIsGunshot || S.ThreatHeardCount >= 2) Score += StrongCueBonus;
	// 교전 중 막 사라진 위협이면 그 자리에서 겨누고 기다리기(HoldAngle)가 먼저다.
	if (S.bThreatEverSeen && S.SinceThreatSeen < RecentlySeenSeconds) Score *= RecentlySeenScale;
	return Score;
}

bool UPDRangedTactic_Ambush::PickWatchPoint(const APDRangedEnemy& Body, const FPDRangedSituation& S, FVector& OutPoint) const
{
	using namespace PDRangedPositionQuery;
	FRequest Request = MakeRequest(Body, S, EGoal::Cover);
	Request.MinDistance = 100.0f;
	Request.MaxDistance = MaxMoveDistance;
	Request.Samples = 16;
	Request.ExposurePenalty = 0.5f;
	// 소리 난 쪽으로 다가가지 않는다(기다리는 것이다).
	Request.bAvoidApproach = true;
	FResult Result;
	if (PDRangedPositionQuery::Find(Request, Result))
	{
		// 엄폐에서 내민 자리에서 기다린다: 옆으로 내밀 수 있으면 그 자리, 아니면 낮은 엄폐 위로 선 자리.
		if (Result.Cover.bCanPeekLeft || Result.Cover.bCanPeekRight)
		{
			const bool bLeft = Result.Cover.bCanPeekLeft && (!Result.Cover.bCanPeekRight || FMath::RandBool());
			OutPoint = bLeft ? Result.Cover.PeekLeft : Result.Cover.PeekRight;
			return true;
		}
		if (Result.Cover.bCanPeekStand)
		{
			OutPoint = Result.Location;
			return true;
		}
	}
	Request.Goal = EGoal::SeeThreat;
	if (PDRangedPositionQuery::Find(Request, Result))
	{
		OutPoint = Result.Location;
		return true;
	}
	// 옮길 자리가 없으면 지금 자리에서 그쪽이 보일 때만 그대로 기다린다.
	float StandingEye, CrouchedEye;
	PDRangedPositionQuery::GetEyeHeights(Body, StandingEye, CrouchedEye);
	if (PDRangedPositionQuery::IsShootableFrom(*Body.GetWorld(), Body.GetNavAgentLocation(), StandingEye, Request.ThreatEye, &Body, S.Threat.Get()))
	{
		OutPoint = Body.GetNavAgentLocation();
		return true;
	}
	return false;
}

void UPDRangedTactic_Ambush::AimAt(APDRangedEnemyController& AI, const FVector& Point)
{
	AimPoint = Point;
	AI.LookAtPoint(Point);
	AI.SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, Point));
}

void UPDRangedTactic_Ambush::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	bWaiting = false;
	bHasSpot = false;
	Elapsed = 0.0f;
	MoveId = FAIRequestID::InvalidRequest;
	if (!AI || !Body) return;
	const FPDRangedSituation& S = AI->GetSituation();
	FVector Point;
	if (!PickWatchPoint(*Body, S, Point))
	{
		Detail = TEXT("no watch spot");
		return;
	}
	bHasSpot = true;
	Body->SetCrouchStance(false);
	Body->SetCombatAiming(true);
	AimAt(*AI, S.ThreatLocation + FVector(0.0f, 0.0f, 50.0f));
	MoveId = AI->MoveToPoint(Point, 30.0f, EPDRangedMovePace::Walk);
	Detail = TEXT("moving to watch");
}

EPDAIOptionStatus UPDRangedTactic_Ambush::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body || !bHasSpot) return EPDAIOptionStatus::Finished;
	Elapsed += DeltaSeconds;
	const FPDRangedSituation& S = AI->GetSituation();
	// 새 정보로 추정 위치가 크게 옮겨 가면 그쪽을 겨눈다.
	const FVector NewPoint = S.ThreatLocation + FVector(0.0f, 0.0f, 50.0f);
	if (S.bHasThreat && FVector::DistSquared(NewPoint, AimPoint) > FMath::Square(400.0f)) AimAt(*AI, NewPoint);
	if (!bWaiting)
	{
		if (AI->IsMoveActive(MoveId) && Elapsed < MoveTimeoutSeconds) return EPDAIOptionStatus::Running;
		bWaiting = true;
		WaitRemaining = RandomIn(WaitSeconds);
		// 웅크려도 그 자리가 보일 때만 웅크린다.
		if (FMath::FRand() < CrouchChance)
		{
			float StandingEye, CrouchedEye;
			PDRangedPositionQuery::GetEyeHeights(*Body, StandingEye, CrouchedEye);
			if (PDRangedPositionQuery::IsVisibleFrom(*Body->GetWorld(), Body->GetNavAgentLocation(), CrouchedEye, AimPoint, Body, S.Threat.Get()))
			{
				Body->SetCrouchStance(true);
			}
		}
		AI->BeginHeadScan(15.0f);
		Detail = TEXT("waiting");
	}
	WaitRemaining -= DeltaSeconds;
	return WaitRemaining > 0.0f ? EPDAIOptionStatus::Running : EPDAIOptionStatus::Finished;
}

void UPDRangedTactic_Ambush::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain))
	{
		StopOwnMove(*AI, MoveId);
		AI->EndHeadScan();
	}
}
