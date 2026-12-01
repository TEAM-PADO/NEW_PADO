#include "PDRangedTactic_Engage.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"
#include "PADO/AI/RangedEnemy/PDRangedPositionQuery.h"

UPDRangedTactic_Engage::UPDRangedTactic_Engage()
{
	Inertia = 0.1f;
	CommitSeconds = FVector2D(0.4, 0.8);
}

float UPDRangedTactic_Engage::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	const APDRangedEnemy* Body = GetBody(Brain);
	if (!Body || !S.bThreatSpotted) return 0.0f;
	// 화염처럼 스스로 거리를 잡는 공격은 맞힐 곳 여부와 관계없이 그 능력에 맡긴다.
	if (!Body->UsesTacticalFireControl()) return BaseScore;
	return S.bHasFireLine ? BaseScore : NoFireLineScore;
}

void UPDRangedTactic_Engage::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body) return;
	const FPDRangedSituation& S = AI->GetSituation();
	Target = S.Threat;
	AI->LookAtActor(Target.Get());
	Body->SetCombatAiming(true);
	AI->SetFireOrder(FPDRangedFireOrder::Engage(true));
	UnseenSeconds = 0.0f;
	MoveId = FAIRequestID::InvalidRequest;
	NextSidestepIn = RandomIn(SidestepIntervalSeconds);
	if (!Body->UsesTacticalFireControl()) { Detail = TEXT("ability"); return; }
	// 달리던 중이면 멈춰 선다. 이미 웅크렸으면 그대로 둔다.
	AI->StopMovement();
	const float CrouchChance = FMath::Lerp(CrouchChanceNear, CrouchChanceFar, Ramp(S.ThreatDistance, 800.0f, FarDistance));
	if (!S.bCrouched && FMath::FRand() < CrouchChance) Body->SetCrouchStance(true);
	Detail = Body->bIsCrouched ? TEXT("crouched") : TEXT("standing");
}

EPDAIOptionStatus UPDRangedTactic_Engage::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body) return EPDAIOptionStatus::Finished;
	const FPDRangedSituation& S = AI->GetSituation();
	if (!S.bThreatSpotted)
	{
		UnseenSeconds += DeltaSeconds;
		return UnseenSeconds > LostToleranceSeconds ? EPDAIOptionStatus::Finished : EPDAIOptionStatus::Running;
	}
	UnseenSeconds = 0.0f;
	if (S.Threat != Target)
	{
		Target = S.Threat;
		AI->LookAtActor(Target.Get());
	}
	if (!Body->UsesTacticalFireControl()) return EPDAIOptionStatus::Running;
	if (AI->IsMoveActive(MoveId)) return EPDAIOptionStatus::Running;
	NextSidestepIn -= DeltaSeconds;
	if (NextSidestepIn <= 0.0f)
	{
		NextSidestepIn = RandomIn(SidestepIntervalSeconds);
		if (FMath::FRand() < SidestepChance) TrySidestep(*AI, *Body);
	}
	return EPDAIOptionStatus::Running;
}

void UPDRangedTactic_Engage::TrySidestep(APDRangedEnemyController& AI, APDRangedEnemy& Body)
{
	const FPDRangedSituation& S = AI.GetSituation();
	PDRangedPositionQuery::FRequest Request;
	Request.Pawn = &Body;
	Request.Threat = S.Threat.Get();
	Request.ThreatEye = GetThreatEye(S);
	Request.Goal = PDRangedPositionQuery::EGoal::SeeThreat;
	Request.MinDistance = 100.0f;
	Request.MaxDistance = 250.0f;
	Request.Samples = 8;
	PDRangedPositionQuery::FResult Result;
	if (!PDRangedPositionQuery::Find(Request, Result)) return;
	// 웅크린 채로 옆걸음하면 느리다. 대부분 일어서서 옮긴다.
	if (Body.bIsCrouched && FMath::FRand() < 0.7f) Body.SetCrouchStance(false);
	MoveId = AI.MoveToPoint(Result.Location, 40.0f, EPDRangedMovePace::Walk);
	Detail = TEXT("sidestep");
}

void UPDRangedTactic_Engage::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain)) StopOwnMove(*AI, MoveId);
	Target.Reset();
}
