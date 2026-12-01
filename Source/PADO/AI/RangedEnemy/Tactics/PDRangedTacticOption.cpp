#include "PDRangedTacticOption.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"
#include "EngineUtils.h"

APDRangedEnemyController* UPDRangedTacticOption::GetAI(const UPDAIUtilityBrainComponent& Brain)
{
	return Cast<APDRangedEnemyController>(Brain.GetOwner());
}

APDRangedEnemy* UPDRangedTacticOption::GetBody(const UPDAIUtilityBrainComponent& Brain)
{
	const APDRangedEnemyController* AI = GetAI(Brain);
	return AI ? AI->GetEnemy() : nullptr;
}

const FPDRangedSituation& UPDRangedTacticOption::GetSituation(const UPDAIUtilityBrainComponent& Brain)
{
	static const FPDRangedSituation Empty;
	const APDRangedEnemyController* AI = GetAI(Brain);
	return AI ? AI->GetSituation() : Empty;
}

float UPDRangedTacticOption::Ramp(const float Value, const float Zero, const float One)
{
	if (FMath::IsNearlyEqual(Zero, One)) return Value >= One ? 1.0f : 0.0f;
	return FMath::Clamp((Value - Zero) / (One - Zero), 0.0f, 1.0f);
}

float UPDRangedTacticOption::RandomIn(const FVector2D& Range)
{
	const float Min = FMath::Min(Range.X, Range.Y);
	const float Max = FMath::Max(Range.X, Range.Y);
	return FMath::FRandRange(Min, Max);
}

FVector UPDRangedTacticOption::GetThreatEye(const FPDRangedSituation& Situation)
{
	if (Situation.bThreatSpotted)
	{
		if (const AActor* Threat = Situation.Threat.Get())
		{
			FVector Eye;
			FRotator Rotation;
			Threat->GetActorEyesViewPoint(Eye, Rotation);
			return Eye;
		}
	}
	return Situation.ThreatLocation + FVector(0.0f, 0.0f, 70.0f);
}

void UPDRangedTacticOption::StopOwnMove(APDRangedEnemyController& AI, FAIRequestID& MoveId)
{
	if (AI.IsMoveActive(MoveId)) AI.StopMovement();
	MoveId = FAIRequestID::InvalidRequest;
}

PDRangedPositionQuery::FRequest UPDRangedTacticOption::MakeRequest(const APDRangedEnemy& Body, const FPDRangedSituation& Situation,
	const PDRangedPositionQuery::EGoal Goal)
{
	PDRangedPositionQuery::FRequest Request;
	Request.Pawn = &Body;
	Request.Threat = Situation.Threat.Get();
	Request.ThreatEye = GetThreatEye(Situation);
	Request.ThreatSpread = Situation.GetCoverSpread();
	Request.Goal = Goal;
	return Request;
}

int32 UPDRangedTacticOption::CountAlliesClosingIn(const APDRangedEnemyController& Self, const AActor* Threat, FVector* OutAllyGoal)
{
	UWorld* World = Self.GetWorld();
	if (!World || !Threat) return 0;
	int32 Count = 0;
	for (TActorIterator<APDRangedEnemy> It(World); It; ++It)
	{
		if (!It->IsAlive()) continue;
		const APDRangedEnemyController* Other = Cast<APDRangedEnemyController>(It->GetController());
		if (!Other || Other == &Self || Other->GetSquadRoleThreat() != Threat) continue;
		const EPDRangedSquadRole Role = Other->GetSquadRole();
		if (Role != EPDRangedSquadRole::Advance && Role != EPDRangedSquadRole::Flank) continue;
		// 역할만 있고 실제로 움직이지 않는 동료(길이 없거나 도착해 살피는 중)는 세지 않는다.
		FVector MovingTo;
		if (!Other->GetActiveMoveGoal(MovingTo)) continue;
		if (Count == 0 && OutAllyGoal) *OutAllyGoal = Other->GetSquadRoleGoal();
		++Count;
	}
	return Count;
}

void UPDRangedTacticOption::FaceThreatFromPosition(APDRangedEnemyController& AI, APDRangedEnemy& Body, const FPDRangedSituation& Situation,
	const bool bCrouch)
{
	Body.SetCrouchStance(bCrouch);
	Body.SetCombatAiming(true);
	if (Situation.bThreatSpotted)
	{
		AI.LookAtActor(Situation.Threat.Get());
		AI.SetFireOrder(FPDRangedFireOrder::Engage(true));
		return;
	}
	const FVector Point = Situation.ThreatLocation + FVector(0.0f, 0.0f, 50.0f);
	AI.LookAtPoint(Point);
	AI.SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, Point));
}
