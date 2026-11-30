#include "PDRangedTactic_HoldAngle.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"
#include "PADO/AI/RangedEnemy/PDRangedPositionQuery.h"
#include "GameFramework/CharacterMovementComponent.h"

UPDRangedTactic_HoldAngle::UPDRangedTactic_HoldAngle()
{
	Inertia = 0.1f;
	CommitSeconds = FVector2D(1.0, 2.0);
	CooldownSeconds = FVector2D(4.0, 8.0);
}

float UPDRangedTactic_HoldAngle::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	if (!S.bHasThreat || S.bThreatSpotted || !S.bThreatEverSeen || S.SinceThreatSeen > MaxSinceSeen || S.ThreatConfidence < 0.3f) return 0.0f;
	float Score = FMath::Lerp(FreshScore, 0.25f, Ramp(S.SinceThreatSeen, 0.0f, MaxSinceSeen));
	// 보이지 않는 곳에서 쏘고 있으면 한자리를 겨누고 있을 때가 아니다.
	if (S.IsUnderFire(1.5f)) Score *= 0.5f;
	return Score;
}

void UPDRangedTactic_HoldAngle::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body) return;
	const FPDRangedSituation& S = AI->GetSituation();
	AI->StopMovement();
	// 사라진 자리의 가슴 높이를 겨눈다.
	const FVector Point = S.ThreatLastSeenLocation + FVector(0.0f, 0.0f, 50.0f);
	AI->LookAtPoint(Point);
	Body->SetCombatAiming(true);
	AI->SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, Point));
	// 웅크려도 그 자리가 보일 때만 웅크린다.
	if (!S.bCrouched && FMath::FRand() < CrouchChance && Body->GetCharacterMovement())
	{
		const float CrouchedEye = Body->GetCharacterMovement()->GetCrouchedHalfHeight() * 2.0f - 10.0f;
		if (PDRangedPositionQuery::IsVisibleFrom(*Body->GetWorld(), Body->GetNavAgentLocation(), CrouchedEye, Point, Body, S.Threat.Get()))
		{
			Body->SetCrouchStance(true);
		}
	}
	Remaining = RandomIn(HoldSeconds);
	Detail = TEXT("watching");
}

EPDAIOptionStatus UPDRangedTactic_HoldAngle::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	Remaining -= DeltaSeconds;
	return Remaining > 0.0f ? EPDAIOptionStatus::Running : EPDAIOptionStatus::Finished;
}

void UPDRangedTactic_HoldAngle::End(UPDAIUtilityBrainComponent& Brain)
{
}
