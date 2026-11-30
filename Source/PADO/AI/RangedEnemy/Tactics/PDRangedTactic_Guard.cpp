#include "PDRangedTactic_Guard.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"

UPDRangedTactic_Guard::UPDRangedTactic_Guard()
{
	Inertia = 0.0f;
	CommitSeconds = FVector2D(0.3, 0.6);
}

float UPDRangedTactic_Guard::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	return S.bHasThreat && !S.bThreatSpotted ? BaseScore : 0.0f;
}

void UPDRangedTactic_Guard::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body) return;
	const FPDRangedSituation& S = AI->GetSituation();
	AI->StopMovement();
	LookPoint = S.ThreatLocation + FVector(0.0f, 0.0f, 50.0f);
	AI->LookAtPoint(LookPoint);
	const bool bRaise = S.AlertLevel >= 0.4f;
	Body->SetCombatAiming(bRaise);
	AI->SetFireOrder(bRaise ? FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, LookPoint) : FPDRangedFireOrder::Hold());
	AI->BeginHeadScan(25.0f);
	Detail = TEXT("holding");
}

EPDAIOptionStatus UPDRangedTactic_Guard::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	if (!AI) return EPDAIOptionStatus::Finished;
	const FPDRangedSituation& S = AI->GetSituation();
	const FVector NewPoint = S.ThreatLocation + FVector(0.0f, 0.0f, 50.0f);
	if (S.bHasThreat && FVector::DistSquared(NewPoint, LookPoint) > FMath::Square(150.0f))
	{
		LookPoint = NewPoint;
		AI->LookAtPoint(LookPoint);
		if (AI->GetFireOrder().Mode == EPDRangedFireMode::Ambush) AI->SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, LookPoint));
	}
	return EPDAIOptionStatus::Running;
}

void UPDRangedTactic_Guard::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain)) AI->EndHeadScan();
}
