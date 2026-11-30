#include "PDRangedTactic_Advance.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"

UPDRangedTactic_Advance::UPDRangedTactic_Advance()
{
	Inertia = 0.1f;
	CommitSeconds = FVector2D(1.5, 3.0);
	CooldownSeconds = FVector2D(2.0, 4.0);
}

float UPDRangedTactic_Advance::ComputePushScore(const FPDRangedSituation& S) const
{
	if (S.bThreatSpotted || S.ThreatState == EPDAIThreatState::Suspected || S.ThreatConfidence < 0.2f) return 0.0f;
	// 소리만 들은 단서는 확인하러 가기가 맡는다. 싸운 적이 있는 위협에게만 엄폐를 끼고 다가간다.
	const bool bFought = (S.bThreatHasAttacked && S.SinceThreatAttacked < AttackedWithinSeconds)
		|| (S.bThreatEverSeen && S.SinceThreatSeen < SeenWithinSeconds);
	if (!bFought) return 0.0f;
	float Score = PushScore + 0.1f * S.ThreatConfidence;
	// 총탄이 날아오는 중에는 나서지 않는다. 많이 다쳤으면 다가가지 않는다. 이미 가까우면 기다리기·확인에 맡긴다.
	if (S.IsUnderFire(1.5f)) Score *= 0.5f;
	if (S.HealthRatio < 0.35f) Score *= 0.4f;
	if (S.ThreatDistance < 600.0f) Score *= 0.5f;
	return Score;
}

float UPDRangedTactic_Advance::ComputeRetreatScore(const FPDRangedSituation& S) const
{
	const bool bDanger = S.SinceShotAt < 10.0f || (S.bThreatEverSeen && S.SinceThreatSeen < 5.0f);
	if (!bDanger) return 0.0f;
	float Score = 0.0f;
	if (S.HealthRatio < RetreatHealthRatio)
	{
		Score = RetreatScore * (0.5f + 0.5f * Ramp(S.HealthRatio, RetreatHealthRatio, RetreatHealthRatio * 0.4f));
	}
	// 보이지 않는 먼 곳에서 일방적으로 맞고 있다.
	if (!S.bThreatSpotted && S.bThreatHasAttacked && S.SinceThreatAttacked < 8.0f && S.ThreatDistance > OutrangedDistance)
	{
		Score = FMath::Max(Score, OutrangedRetreatScore);
	}
	if (S.NearbyAllies > 0) Score *= WithAlliesRetreatScale;
	return Score;
}

float UPDRangedTactic_Advance::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	const APDRangedEnemy* Body = GetBody(Brain);
	const APDRangedEnemyController* AI = GetAI(Brain);
	if (!Body || !AI || !Body->UsesTacticalFireControl() || !S.bHasThreat) return 0.0f;
	float Push = ComputePushScore(S);
	// 동료가 이미 그 위협 쪽으로 다가가거나 돌고 있으면 나까지 나서지 않는 쪽이 낫다(하는 중이면 그대로 둔다).
	if (Push > 0.0f && Brain.GetActiveOption() != this && CountAlliesClosingIn(*AI, S.Threat.Get()) > 0) Push *= AllyClosingInScale;
	return FMath::Max(Push, ComputeRetreatScore(S));
}

bool UPDRangedTactic_Advance::FindBound(const APDRangedEnemy& Body, const FPDRangedSituation& S, const EMode InMode,
	const float FlankSide, PDRangedPositionQuery::FResult& OutResult) const
{
	PDRangedPositionQuery::FRequest Request = MakeRequest(Body, S, PDRangedPositionQuery::EGoal::Cover);
	Request.MinDistance = MinBoundDistance;
	Request.MaxDistance = MaxBoundDistance;
	Request.Samples = 18;
	Request.MaxDetourRatio = 1.6f;
	Request.ExposurePenalty = ExposurePenalty;
	switch (InMode)
	{
	case EMode::Push:
		Request.bAvoidApproach = false;
		Request.DistanceChangeMax = -MinDistanceGain;
		Request.FlankPreference = 0.2f;
		break;
	case EMode::Flank:
	{
		Request.bAvoidApproach = false;
		Request.DistanceChangeMax = MinDistanceGain;
		// 먼 위협은 한 구간으로 각도가 크게 바뀌지 않는다. 한 구간에 닿을 수 있는 각도까지만 요구한다.
		const float Reachable = FMath::RadiansToDegrees(FMath::Atan2(MaxBoundDistance * 0.5f, FMath::Max(S.ThreatDistance, 1.0f)));
		Request.MinFlankDegrees = FMath::Min(FlankDegrees, Reachable);
		Request.FlankPreference = 0.8f;
		Request.FlankSide = FlankSide;
		break;
	}
	case EMode::Retreat:
		Request.bAvoidApproach = true;
		Request.DistanceChangeMin = MinDistanceGain;
		Request.bRequirePeek = false;
		break;
	}
	if (PDRangedPositionQuery::Find(Request, OutResult)) return true;
	if (InMode != EMode::Retreat) return false;
	// 물러날 엄폐가 없으면 가려지기만 하는 먼 자리라도 간다.
	Request.Goal = PDRangedPositionQuery::EGoal::HideFromThreat;
	return PDRangedPositionQuery::Find(Request, OutResult);
}

void UPDRangedTactic_Advance::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	MoveId = FAIRequestID::InvalidRequest;
	bFound = false;
	bArrived = false;
	bNeedsCrouch = false;
	bHasRole = false;
	Elapsed = 0.0f;
	if (!AI || !Body) return;
	const FPDRangedSituation& S = AI->GetSituation();
	const float Push = ComputePushScore(S);
	const float Retreat = ComputeRetreatScore(S);
	// 동료가 이미 다가가거나 돌고 있으면, 나는 그 동료의 반대쪽으로 돈다.
	FVector AllyGoal;
	float FlankSide = 0.0f;
	const bool bAllyClosingIn = CountAlliesClosingIn(*AI, S.Threat.Get(), &AllyGoal) > 0;
	if (bAllyClosingIn)
	{
		FlankSide = -PDRangedPositionQuery::GetFlankSide(GetThreatEye(S), Body->GetNavAgentLocation(), AllyGoal);
	}
	if (Retreat > 0.0f && FMath::FRand() * (Push + Retreat) < Retreat) Mode = EMode::Retreat;
	else if (bAllyClosingIn) Mode = EMode::Flank;
	else Mode = FMath::FRand() < FlankChance ? EMode::Flank : EMode::Push;
	PDRangedPositionQuery::FResult Result;
	bool bHasBound = FindBound(*Body, S, Mode, FlankSide, Result);
	if (!bHasBound && Mode != EMode::Retreat)
	{
		// 한쪽으로 갈 엄폐가 없으면 다른 쪽을 본다.
		Mode = Mode == EMode::Push ? EMode::Flank : EMode::Push;
		bHasBound = FindBound(*Body, S, Mode, FlankSide, Result);
	}
	if (!bHasBound)
	{
		Detail = TEXT("no covered route");
		return;
	}
	bNeedsCrouch = Result.bNeedsCrouch;
	Body->SetCrouchStance(false);
	const bool bRun = Result.PathExposure > SprintExposure;
	if (bRun)
	{
		// 많이 드러나는 길은 가는 쪽을 보고 쏘지 않고 뛴다.
		MoveId = AI->MoveToPoint(Result.Location, 40.0f, EPDRangedMovePace::Sprint);
		AI->LookAlongMovement();
		AI->SetFireOrder(FPDRangedFireOrder::Hold());
		Body->SetCombatAiming(false);
	}
	else
	{
		// 덜 드러나는 길은 위협이 있던 쪽을 겨누며 옮기고, 그 근처에 나타나면 쏜다.
		MoveId = AI->MoveToPoint(Result.Location, 40.0f, EPDRangedMovePace::Jog);
		const FVector Point = S.ThreatLocation + FVector(0.0f, 0.0f, 50.0f);
		AI->LookAtPoint(Point);
		Body->SetCombatAiming(true);
		AI->SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, Point));
	}
	bFound = MoveId.IsValid();
	// 다가가기·측면은 동료에게 보이게 둔다(동료가 다른 쪽으로 돌거나 제압 사격을 하도록).
	if (bFound && Mode != EMode::Retreat)
	{
		AI->SetSquadRole(Mode == EMode::Push ? EPDRangedSquadRole::Advance : EPDRangedSquadRole::Flank, S.Threat.Get(), Result.Location);
		bHasRole = true;
	}
	const TCHAR* ModeName = Mode == EMode::Push ? TEXT("push") : (Mode == EMode::Flank ? TEXT("flank") : TEXT("retreat"));
	Detail = FString::Printf(TEXT("%s%s%s"), ModeName, bRun ? TEXT(" run") : TEXT(""), bAllyClosingIn ? TEXT(" (other side)") : TEXT(""));
}

EPDAIOptionStatus UPDRangedTactic_Advance::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body || !bFound) return EPDAIOptionStatus::Finished;
	Elapsed += DeltaSeconds;
	const FPDRangedSituation& S = AI->GetSituation();
	if (!bArrived)
	{
		// 겨누며 가는 중에 위협이 보이면 그쪽을 본다(뛰는 중이면 도착을 먼저 한다).
		if (S.bThreatSpotted && AI->GetFireOrder().Mode != EPDRangedFireMode::HoldFire && AI->GetFocusActor() != S.Threat.Get())
		{
			AI->LookAtActor(S.Threat.Get());
			AI->SetFireOrder(FPDRangedFireOrder::Engage(true));
		}
		if (AI->IsMoveActive(MoveId) && Elapsed < TimeoutSeconds) return EPDAIOptionStatus::Running;
		bArrived = true;
		SettleRemaining = RandomIn(SettleSeconds);
		FaceThreatFromPosition(*AI, *Body, S, bNeedsCrouch);
		Detail = TEXT("settling");
	}
	SettleRemaining -= DeltaSeconds;
	return SettleRemaining > 0.0f ? EPDAIOptionStatus::Running : EPDAIOptionStatus::Finished;
}

void UPDRangedTactic_Advance::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain))
	{
		StopOwnMove(*AI, MoveId);
		if (bHasRole) AI->ClearSquadRole();
	}
	bHasRole = false;
}
