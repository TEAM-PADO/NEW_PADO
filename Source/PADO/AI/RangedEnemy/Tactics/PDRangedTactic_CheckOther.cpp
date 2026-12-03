#include "PDRangedTactic_CheckOther.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"

namespace
{
	/** 이 시간 안에 총탄이 날아왔으면 조용하지 않다. 쏜 쪽은 돌아보기·엄폐가 맡는다. */
	constexpr float UnderFireSeconds = 1.5f;
}

UPDRangedTactic_CheckOther::UPDRangedTactic_CheckOther()
{
	RepeatSeconds = FVector2D(5.0, 9.0);
}

float UPDRangedTactic_CheckOther::EvaluateScore(const FPDRangedSituation& S, const float InQuietDelay) const
{
	if (!S.bHasThreat || S.bThreatSpotted || S.ThreatState == EPDAIThreatState::Suspected) return 0.0f;
	if (!S.bHasOtherThreat || S.OtherThreatConfidence < MinConfidence || !S.bOtherThreatOutOfView) return 0.0f;
	if (IsWaiting(S, S.OtherThreat) || S.IsUnderFire(UnderFireSeconds)) return 0.0f;
	// 주 위협을 놓친 뒤, 그리고 마지막 총탄 뒤로 조용한 시간.
	const float SinceMain = S.bThreatEverSeen ? S.SinceThreatSeen : S.SinceThreatInfo;
	const float Quiet = FMath::Min(SinceMain, S.SinceShotAt);
	if (Quiet < InQuietDelay) return 0.0f;
	return FMath::Lerp(MinScore, MaxScore, Ramp(Quiet, InQuietDelay, InQuietDelay + ScoreRampSeconds));
}

AActor* UPDRangedTactic_CheckOther::ChooseTarget(const UPDAIUtilityBrainComponent& Brain, FVector& OutLocation, float& OutScore) const
{
	OutScore = 0.0f;
	const FPDRangedSituation& S = GetSituation(Brain);
	if (!S.bHasThreat || S.bThreatSpotted || DelayThreat != S.Threat)
	{
		DelayThreat = S.Threat;
		QuietDelay = RandomIn(QuietSeconds);
	}
	OutScore = EvaluateScore(S, QuietDelay);
	if (OutScore <= 0.0f) return nullptr;
	OutLocation = S.OtherThreatLocation;
	return S.OtherThreat.Get();
}
