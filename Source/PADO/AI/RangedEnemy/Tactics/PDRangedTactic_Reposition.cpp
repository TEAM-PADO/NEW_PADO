#include "PDRangedTactic_Reposition.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"
#include "PADO/AI/RangedEnemy/PDRangedPositionQuery.h"

UPDRangedTactic_Reposition::UPDRangedTactic_Reposition()
{
	Inertia = 0.15f;
	CommitSeconds = FVector2D(0.8, 1.4);
	CooldownSeconds = FVector2D(2.5, 4.5);
	// 맞아서 시작한 이동을 또 맞았다고 처음부터 다시 하지 않는다.
	bInterruptibleByUrgentEvents = false;
}

float UPDRangedTactic_Reposition::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	const APDRangedEnemy* Body = GetBody(Brain);
	if (!Body || !Body->UsesTacticalFireControl() || !S.bHasThreat) return 0.0f;
	if (!S.bThreatSpotted && S.SinceThreatSeen > 4.0f) return 0.0f;
	float Score = 0.0f;
	if (S.SinceDamaged <= 1.2f) Score = FMath::Max(Score, HitScore);
	if (S.ThreatReacquires >= PeekCount) Score = FMath::Max(Score, PeekedScore);
	if (S.IsUnderFire(1.0f) && S.bThreatSpotted) Score = FMath::Max(Score, NearMissScore);
	if (S.bThreatSpotted && !S.bHasFireLine) Score = FMath::Max(Score, NoFireLineScore);
	// 많이 다쳤으면 다른 각도를 찾기보다 사선에서 벗어나는 쪽이 낫다.
	if (S.HealthRatio < 0.35f) Score *= 0.7f;
	// 엄폐에서 내밀다 다시 보는 것도 다시 확정으로 세지므로, 엄폐에 있으면 낮춘다.
	if (S.bInCover && Brain.GetActiveOption() != this) Score *= InCoverScale;
	return Score;
}

void UPDRangedTactic_Reposition::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	Elapsed = 0.0f;
	bFound = false;
	MoveId = FAIRequestID::InvalidRequest;
	if (!AI || !Body) return;
	const FPDRangedSituation& S = AI->GetSituation();
	PDRangedPositionQuery::FRequest Request = MakeRequest(*Body, S, PDRangedPositionQuery::EGoal::Cover);
	Request.MinDistance = MinDistance;
	Request.MaxDistance = MaxDistance;
	PDRangedPositionQuery::FResult Result;
	// 내밀어 쏠 수 있는 엄폐를 먼저 본다. 없으면(또는 이번에는) 위협이 보이기만 하는 자리로 간다.
	bool bCover = FMath::FRand() < CoverPreference && PDRangedPositionQuery::Find(Request, Result);
	if (!bCover)
	{
		Request.Goal = PDRangedPositionQuery::EGoal::SeeThreat;
		if (!PDRangedPositionQuery::Find(Request, Result))
		{
			Detail = TEXT("no spot");
			return;
		}
	}
	Body->SetCrouchStance(false);
	MoveId = AI->MoveToPoint(Result.Location, 50.0f, EPDRangedMovePace::Jog);
	bFound = MoveId.IsValid();
	Body->SetCombatAiming(true);
	if (S.bThreatSpotted)
	{
		AI->LookAtActor(S.Threat.Get());
		AI->SetFireOrder(FPDRangedFireOrder::Engage(true));
	}
	else
	{
		const FVector Point = S.ThreatLastSeenLocation + FVector(0.0f, 0.0f, 50.0f);
		AI->LookAtPoint(Point);
		AI->SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, Point));
	}
	Detail = bCover ? TEXT("moving to cover") : TEXT("moving");
}

EPDAIOptionStatus UPDRangedTactic_Reposition::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	if (!AI || !bFound) return EPDAIOptionStatus::Finished;
	Elapsed += DeltaSeconds;
	const FPDRangedSituation& S = AI->GetSituation();
	if (S.bThreatSpotted && AI->GetFocusActor() != S.Threat.Get())
	{
		AI->LookAtActor(S.Threat.Get());
		AI->SetFireOrder(FPDRangedFireOrder::Engage(true));
	}
	if (Elapsed >= TimeoutSeconds || !AI->IsMoveActive(MoveId)) return EPDAIOptionStatus::Finished;
	return EPDAIOptionStatus::Running;
}

void UPDRangedTactic_Reposition::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain)) StopOwnMove(*AI, MoveId);
}
