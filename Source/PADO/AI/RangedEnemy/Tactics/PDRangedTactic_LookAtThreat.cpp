#include "PDRangedTactic_LookAtThreat.h"

#include "PADO/AI/Components/PDAIThreatMemoryComponent.h"
#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"

namespace
{
	/** 추정 위치가 이만큼 바뀌면(새로 맞아 정보가 바뀜) 다시 겨눈다. */
	constexpr float LookPointUpdateDistance = 100.0f;
	/** 겨누는 높이(가슴). */
	constexpr float ChestHeight = 50.0f;
	/** 다시 확인해도 되는 시각이 이만큼 지난 기록은 지운다. */
	constexpr double LookRecordKeepSeconds = 10.0;
}

UPDRangedTactic_LookAtThreat::UPDRangedTactic_LookAtThreat()
{
	Inertia = 0.15f;
	CommitSeconds = FVector2D(0.8, 1.2);
	// 확인하는 중에 또 맞았다고 처음부터 다시 하지 않는다. 그쪽이 보이면 스스로 끝낸다.
	bInterruptibleByUrgentEvents = false;
}

AActor* UPDRangedTactic_LookAtThreat::ChooseTarget(const UPDAIUtilityBrainComponent& Brain, FVector& OutLocation, float& OutScore) const
{
	OutScore = 0.0f;
	return nullptr;
}

bool UPDRangedTactic_LookAtThreat::IsWaiting(const FPDRangedSituation& S, const TWeakObjectPtr<AActor>& Threat) const
{
	const double* Next = NextLookTimes.Find(Threat);
	return Next && S.Time < *Next;
}

double UPDRangedTactic_LookAtThreat::GetNextLookTime(const TWeakObjectPtr<AActor>& Threat) const
{
	const double* Next = NextLookTimes.Find(Threat);
	return Next ? *Next : -1.0;
}

float UPDRangedTactic_LookAtThreat::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	// 확인하는 동안은 시작할 때의 점수를 유지한다(그쪽이 보이거나 확인이 끝나면 스스로 끝낸다).
	if (Brain.GetActiveOption() == this) return ActiveScore;
	FVector Location;
	float ChosenScore = 0.0f;
	return ChooseTarget(Brain, Location, ChosenScore) ? ChosenScore : 0.0f;
}

void UPDRangedTactic_LookAtThreat::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	Phase = EPhase::React;
	PhaseElapsed = 0.0f;
	PhaseRemaining = RandomIn(ReactionSeconds);
	Target.Reset();
	ActiveScore = 0.0f;
	if (!AI) return;
	FVector Location;
	Target = ChooseTarget(Brain, Location, ActiveScore);
	if (!Target.IsValid()) { ActiveScore = 0.0f; return; }
	LookPoint = Location + FVector(0.0f, 0.0f, ChestHeight);
	// 반응하는 동안은 하던 대로 둔다(보던 쪽을 보고, 쏘던 상대를 쏜다). 걷던 중이면 멈춰 선다.
	AI->StopMovement();
	Detail = TEXT("reacting");
}

void UPDRangedTactic_LookAtThreat::UpdateLookPoint(APDRangedEnemyController& AI, const FVector& Point)
{
	if (FVector::DistSquared(Point, LookPoint) <= FMath::Square(LookPointUpdateDistance)) return;
	LookPoint = Point;
	AI.LookAtPoint(LookPoint);
	AI.SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, LookPoint));
}

EPDAIOptionStatus UPDRangedTactic_LookAtThreat::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body) return EPDAIOptionStatus::Finished;
	const FPDAIThreatRecord* Record = AI->GetThreatMemory()->Find(Target.Get());
	if (!Target.IsValid() || !Record || Record->bIncapacitated)
	{
		Detail = TEXT("gone");
		return EPDAIOptionStatus::Finished;
	}
	// 보였다. 누구를 상대할지는 주 위협 점수(어그로)가 정한다.
	if (Record->IsSpotted())
	{
		Detail = TEXT("found");
		return EPDAIOptionStatus::Finished;
	}
	PhaseElapsed += DeltaSeconds;
	const FVector Estimate = AI->GetThreatMemory()->GetEstimatedLocation(*Record) + FVector(0.0f, 0.0f, ChestHeight);
	switch (Phase)
	{
	case EPhase::React:
		PhaseRemaining -= DeltaSeconds;
		if (PhaseRemaining > 0.0f) return EPDAIOptionStatus::Running;
		// 추정 위치로 몸을 돌린다. 그 근처에 나타나면(주 위협이 되면) 사격 능력이 짧은 반응으로 쏜다.
		LookPoint = Estimate;
		AI->LookAtPoint(LookPoint);
		Body->SetCombatAiming(true);
		AI->SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, LookPoint));
		Phase = EPhase::Turn;
		PhaseElapsed = 0.0f;
		Detail = TEXT("turning");
		return EPDAIOptionStatus::Running;
	case EPhase::Turn:
	{
		UpdateLookPoint(*AI, Estimate);
		const FVector Forward = Body->GetActorForwardVector().GetSafeNormal2D();
		const FVector ToPoint = (LookPoint - Body->GetActorLocation()).GetSafeNormal2D();
		const bool bFacing = FVector::DotProduct(Forward, ToPoint) >= FMath::Cos(FMath::DegreesToRadians(FacingToleranceDegrees));
		if (bFacing || PhaseElapsed >= TurnTimeoutSeconds)
		{
			Phase = EPhase::Look;
			PhaseElapsed = 0.0f;
			PhaseRemaining = RandomIn(LookSeconds);
			Detail = TEXT("looking");
		}
		return EPDAIOptionStatus::Running;
	}
	case EPhase::Look:
		UpdateLookPoint(*AI, Estimate);
		PhaseRemaining -= DeltaSeconds;
		if (PhaseRemaining > 0.0f) return EPDAIOptionStatus::Running;
		// 못 찾았다. 하던 상대로 돌아간다(다음 판단).
		Detail = TEXT("not found");
		return EPDAIOptionStatus::Finished;
	}
	return EPDAIOptionStatus::Finished;
}

void UPDRangedTactic_LookAtThreat::End(UPDAIUtilityBrainComponent& Brain)
{
	const double Time = Brain.GetTime();
	for (auto It = NextLookTimes.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Value() + LookRecordKeepSeconds <= Time) It.RemoveCurrent();
	}
	// 같은 위협을 곧바로 다시 확인하지 않는다(두 위협 사이를 오가지 않게).
	if (Target.IsValid()) NextLookTimes.Add(Target, Time + RandomIn(RepeatSeconds));
	Target.Reset();
	ActiveScore = 0.0f;
}
