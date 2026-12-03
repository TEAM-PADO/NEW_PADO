#include "PDRangedTactic_Evade.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"

UPDRangedTactic_Evade::UPDRangedTactic_Evade()
{
	Inertia = 0.15f;
	CommitSeconds = FVector2D(1.5, 2.5);
	CooldownSeconds = FVector2D(3.0, 5.0);
	bInterruptibleByUrgentEvents = false;
}

float UPDRangedTactic_Evade::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	const APDRangedEnemy* Body = GetBody(Brain);
	if (!Body || !Body->UsesTacticalFireControl() || !S.bHasThreat) return 0.0f;
	float Score = 0.0f;
	if (S.IsUnderFire(1.5f))
	{
		// 주 위협이 보이지 않거나 사거리 밖에서 쏜다. 또는 주 위협이 보이고 가까워도 옆·뒤의 보이지 않는 위협이 쐈다
		// (엄폐 자리는 그대로 주 위협 기준이다. 돌아보기와 함께 상위 후보로 올라 무작위로 갈린다).
		if (!S.bThreatSpotted || S.ThreatDistance > OutrangedDistance || S.IsSideShooterFiring(1.5f))
		{
			Score = FMath::Max(Score, UnseenShooterScore);
		}
		if (S.HealthRatio < WoundedHealthRatio) Score = FMath::Max(Score, WoundedScore);
	}
	if (S.bThreatSpotted && S.ThreatDistance < ReloadHideDistance && (S.bReloading || S.MagazineRatio <= 0.0f))
	{
		Score = FMath::Max(Score, ReloadScore);
	}
	// 이미 가려진 자리면 옮길 까닭이 적다. 옮기는 중에는 도착할 때까지 낮추지 않는다.
	if (S.bInCover && Brain.GetActiveOption() != this) Score *= InCoverScale;
	return Score;
}

bool UPDRangedTactic_Evade::FindRefuge(const APDRangedEnemy& Body, const FPDRangedSituation& S, PDRangedPositionQuery::FResult& OutResult,
	bool& bOutCover) const
{
	PDRangedPositionQuery::FRequest Request = MakeRequest(Body, S, PDRangedPositionQuery::EGoal::Cover);
	Request.MinDistance = MinDistance;
	Request.MaxDistance = MaxDistance;
	Request.Samples = 16;
	Request.bRequirePeek = false;
	Request.ExposurePenalty = ExposurePenalty;
	bOutCover = PDRangedPositionQuery::Find(Request, OutResult);
	if (bOutCover) return true;
	// 내밀 곳이 붙은 엄폐가 없으면 가려지기만 하는 자리라도 간다.
	Request.Goal = PDRangedPositionQuery::EGoal::HideFromThreat;
	return PDRangedPositionQuery::Find(Request, OutResult);
}

void UPDRangedTactic_Evade::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	MoveId = FAIRequestID::InvalidRequest;
	bFound = false;
	bArrived = false;
	bNeedsCrouch = false;
	Elapsed = 0.0f;
	if (!AI || !Body) return;
	const FPDRangedSituation& S = AI->GetSituation();
	PDRangedPositionQuery::FResult Result;
	bool bCover = false;
	if (!FindRefuge(*Body, S, Result, bCover))
	{
		// 가까이 숨을 곳이 없다. 몸을 낮추고 다음 판단에 맡긴다.
		Body->SetCrouchStance(true);
		Detail = TEXT("no cover nearby");
		return;
	}
	bNeedsCrouch = Result.bNeedsCrouch;
	Body->SetCrouchStance(false);
	const bool bShortHop = S.bThreatSpotted && Result.PathLength <= FireWhileMovingDistance;
	if (bShortHop)
	{
		// 몇 걸음이면 상대를 보며 쏘면서 옮긴다.
		MoveId = AI->MoveToPoint(Result.Location, 40.0f, EPDRangedMovePace::Jog);
		AI->LookAtActor(S.Threat.Get());
		Body->SetCombatAiming(true);
		AI->SetFireOrder(FPDRangedFireOrder::Engage(true));
	}
	else
	{
		// 멀면 가는 쪽을 보고 뛰며 쏘지 않는다.
		MoveId = AI->MoveToPoint(Result.Location, 40.0f, EPDRangedMovePace::Sprint);
		AI->LookAlongMovement();
		AI->SetFireOrder(FPDRangedFireOrder::Hold());
		Body->SetCombatAiming(false);
	}
	bFound = MoveId.IsValid();
	Detail = FString::Printf(TEXT("%s %s"), bShortHop ? TEXT("stepping to") : TEXT("running to"), bCover ? TEXT("cover") : TEXT("concealment"));
}

EPDAIOptionStatus UPDRangedTactic_Evade::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body || !bFound) return EPDAIOptionStatus::Finished;
	Elapsed += DeltaSeconds;
	const FPDRangedSituation& S = AI->GetSituation();
	if (!bArrived)
	{
		if (AI->IsMoveActive(MoveId) && Elapsed < TimeoutSeconds) return EPDAIOptionStatus::Running;
		bArrived = true;
		SettleRemaining = RandomIn(SettleSeconds);
		FaceThreatFromPosition(*AI, *Body, S, bNeedsCrouch || FMath::FRand() < 0.4f);
		Detail = TEXT("settling");
	}
	SettleRemaining -= DeltaSeconds;
	return SettleRemaining > 0.0f ? EPDAIOptionStatus::Running : EPDAIOptionStatus::Finished;
}

void UPDRangedTactic_Evade::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain)) StopOwnMove(*AI, MoveId);
}
