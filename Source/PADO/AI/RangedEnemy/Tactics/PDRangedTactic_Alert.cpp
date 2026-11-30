#include "PDRangedTactic_Alert.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"

UPDRangedTactic_Alert::UPDRangedTactic_Alert()
{
	Inertia = 0.1f;
	CommitSeconds = FVector2D(0.8, 1.5);
	CooldownSeconds = FVector2D(2.0, 4.0);
}

float UPDRangedTactic_Alert::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	if (!S.bHasThreat || S.bThreatSpotted) return 0.0f;
	if (S.ThreatState == EPDAIThreatState::Suspected) return SuspectedScore;
	if (S.SinceThreatInfo <= FreshInfoSeconds && S.ThreatSource != EPDAIThreatInfoSource::Sight) return FreshInfoScore;
	return 0.0f;
}

void UPDRangedTactic_Alert::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body) return;
	const FPDRangedSituation& S = AI->GetSituation();
	AI->StopMovement();
	MoveId = FAIRequestID::InvalidRequest;
	bMovingToCover = false;
	bNeedsCrouch = false;
	LookPoint = S.ThreatLocation + FVector(0.0f, 0.0f, 60.0f);
	AI->LookAtPoint(LookPoint);
	// 경계가 높으면(총성·피격) 총을 들고 그 자리를 겨눈다. 낮으면 고개를 돌려 살핀다.
	const bool bRaise = S.AlertLevel >= 0.5f;
	Body->SetCombatAiming(bRaise);
	AI->SetFireOrder(bRaise ? FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, LookPoint) : FPDRangedFireOrder::Hold());
	if (!bRaise) AI->BeginHeadScan(20.0f);
	Remaining = RandomIn(LookSeconds);
	Detail = S.ThreatState == EPDAIThreatState::Suspected ? TEXT("something there") : TEXT("listening");
	const bool bShot = S.ThreatSource == EPDAIThreatInfoSource::NearMiss || S.ThreatSource == EPDAIThreatInfoSource::Damage
		|| S.IsUnderFire(2.0f);
	// 가까이서 총성이 났다. 트인 곳이면 몇 걸음 안의 엄폐로 몸을 옮기고 그쪽을 겨눈다.
	const bool bNearGunshot = S.ThreatSource == EPDAIThreatInfoSource::Hearing && S.bThreatNoiseIsGunshot
		&& S.SinceThreatInfo <= FreshInfoSeconds && S.ThreatDistance < GunshotCoverDistance;
	if (bNearGunshot && !S.bInCover && Body->UsesTacticalFireControl())
	{
		PDRangedPositionQuery::FRequest Request = MakeRequest(*Body, S, PDRangedPositionQuery::EGoal::Cover);
		Request.MinDistance = 100.0f;
		Request.MaxDistance = GunshotCoverMaxDistance;
		Request.bRequirePeek = false;
		Request.ExposurePenalty = 0.5f;
		PDRangedPositionQuery::FResult Result;
		if (PDRangedPositionQuery::Find(Request, Result))
		{
			Body->SetCrouchStance(false);
			MoveId = AI->MoveToPoint(Result.Location, 40.0f, EPDRangedMovePace::Jog);
			bMovingToCover = AI->IsMoveActive(MoveId);
			bNeedsCrouch = Result.bNeedsCrouch;
			Body->SetCombatAiming(true);
			AI->SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, LookPoint));
			AI->EndHeadScan();
			Detail = TEXT("ducking to cover");
			return;
		}
	}
	if ((bShot || bNearGunshot) && FMath::FRand() < CrouchChanceOnShot) Body->SetCrouchStance(true);
}

EPDAIOptionStatus UPDRangedTactic_Alert::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	if (!AI) return EPDAIOptionStatus::Finished;
	const FPDRangedSituation& S = AI->GetSituation();
	if (bMovingToCover)
	{
		// 엄폐에 닿을 때까지는 살피는 시간을 세지 않는다.
		if (AI->IsMoveActive(MoveId)) return EPDAIOptionStatus::Running;
		bMovingToCover = false;
		if (APDRangedEnemy* Body = GetBody(Brain); Body && (bNeedsCrouch || FMath::FRand() < CrouchChanceOnShot)) Body->SetCrouchStance(true);
		Detail = TEXT("listening");
	}
	// 더 정확한 정보가 들어와 추정 위치가 크게 옮겨 가면 그쪽으로 고개를 돌린다.
	const FVector NewPoint = S.ThreatLocation + FVector(0.0f, 0.0f, 60.0f);
	if (S.bHasThreat && FVector::DistSquared(NewPoint, LookPoint) > FMath::Square(150.0f))
	{
		LookPoint = NewPoint;
		AI->LookAtPoint(LookPoint);
		if (AI->GetFireOrder().Mode == EPDRangedFireMode::Ambush) AI->SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, LookPoint));
	}
	Remaining -= DeltaSeconds;
	return Remaining > 0.0f ? EPDAIOptionStatus::Running : EPDAIOptionStatus::Finished;
}

void UPDRangedTactic_Alert::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain))
	{
		AI->EndHeadScan();
		StopOwnMove(*AI, MoveId);
	}
	bMovingToCover = false;
}
