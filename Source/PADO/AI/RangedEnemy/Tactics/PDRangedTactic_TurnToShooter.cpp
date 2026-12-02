#include "PDRangedTactic_TurnToShooter.h"

#include "PDRangedTactic_Evade.h"
#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"

namespace
{
	/** 개활지 판정(자리 찾기)을 다시 하기까지의 시간과 움직인 거리. 자리 찾기는 선 검사가 많아 판단마다 하지 않는다. */
	constexpr double OpenGroundRecheckSeconds = 1.0;
	constexpr float OpenGroundRecheckDistance = 150.0f;
}

float UPDRangedTactic_TurnToShooter::EvaluateScore(const FPDRangedSituation& S, const bool bOpenGround) const
{
	if (!S.bHasSideShooter || IsWaiting(S, S.SideShooter)) return 0.0f;
	// 마지막으로 쏜 뒤에 이미 봤으면 다시 돌아보지 않는다. 대기하는 동안 쏜 것도 세지 않는다(대기가 끝날 때 뒤늦게 돌아보지 않게).
	if (S.bSideShooterSeenSinceAttack) return 0.0f;
	const double NextLook = GetNextLookTime(S.SideShooter);
	if (NextLook >= 0.0 && S.Time - S.SinceSideShooterAttacked <= NextLook) return 0.0f;
	// 엄폐에 있으면 주 위협에게서는 이미 가려져 있고, 개활지면 숨을 곳이 없다. 둘 다 바로 돌아본다.
	const bool bPriority = S.bInCover || bOpenGround;
	if (S.SinceSideShooterAttacked > (bPriority ? MaxSinceAttacked : QuickReactSeconds)) return 0.0f;
	float Score = PriorityScore;
	if (!bPriority)
	{
		// 숨을 곳이 가까이 있다. 먼저 숨을지(사선에서 벗어나기) 바로 돌아볼지는 무작위로 갈린다.
		// 옆 위협이 가까울수록, 최근 많이 맞을수록 돌아보기 쪽이 높다.
		const float Closeness = Ramp(S.SideShooterDistance, FarDistance, NearDistance);
		const float Damage = S.MaxHealth > 0.0f ? Ramp(S.SideShooterRecentDamage / S.MaxHealth, 0.0f, HeavyDamageRatio) : 0.0f;
		Score = FMath::Lerp(MinScore, MaxScore, 0.5f * (Closeness + Damage));
	}
	if (!S.bSideShooterOutOfView) Score *= InViewScale;
	return Score;
}

bool UPDRangedTactic_TurnToShooter::IsOpenGround(const UPDAIUtilityBrainComponent& Brain, const FPDRangedSituation& S) const
{
	const APDRangedEnemy* Body = GetBody(Brain);
	if (!Body || !S.bHasThreat) return false;
	// 개활지 = 사선에서 벗어나기가 갈 곳이 없다(같은 자리 찾기를 쓴다). 그 후보가 없으면 숨을 곳도 찾지 않는 셈이다.
	const UPDRangedTactic_Evade* Evade = Brain.FindOption<UPDRangedTactic_Evade>();
	if (!Evade) return true;
	const FVector Feet = Body->GetNavAgentLocation();
	if (OpenGroundCheckTime >= 0.0 && S.Time - OpenGroundCheckTime < OpenGroundRecheckSeconds
		&& FVector::DistSquared2D(Feet, OpenGroundCheckLocation) < FMath::Square(OpenGroundRecheckDistance))
	{
		return bCachedOpenGround;
	}
	PDRangedPositionQuery::FResult Result;
	bool bCover = false;
	bCachedOpenGround = !Evade->FindRefuge(*Body, S, Result, bCover);
	OpenGroundCheckTime = S.Time;
	OpenGroundCheckLocation = Feet;
	return bCachedOpenGround;
}

AActor* UPDRangedTactic_TurnToShooter::ChooseTarget(const UPDAIUtilityBrainComponent& Brain, FVector& OutLocation, float& OutScore) const
{
	OutScore = 0.0f;
	const FPDRangedSituation& S = GetSituation(Brain);
	// 자리 찾기 전에 걸러 낸다.
	if (!S.bHasSideShooter || S.SinceSideShooterAttacked > FMath::Max(MaxSinceAttacked, QuickReactSeconds)) return nullptr;
	if (EvaluateScore(S, true) <= 0.0f) return nullptr;
	OutScore = EvaluateScore(S, !S.bInCover && IsOpenGround(Brain, S));
	if (OutScore <= 0.0f) return nullptr;
	OutLocation = S.SideShooterLocation;
	return S.SideShooter.Get();
}
