#include "PDRangedTactic_CoverFight.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/Components/PDAIWeaponControlComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"

namespace
{
	/** 내민 자리(최대 120cm 옆)까지 엄폐 자리 근처로 본다. */
	constexpr float NearSpotDistance = 180.0f;
	/** 옆으로 나가거나 돌아오는 걸음이 이 시간을 넘으면 도착한 것으로 친다(막혔을 때). */
	constexpr float StepTimeoutSeconds = 2.0f;
}

UPDRangedTactic_CoverFight::UPDRangedTactic_CoverFight()
{
	Inertia = 0.15f;
	CommitSeconds = FVector2D(2.5, 4.0);
	CooldownSeconds = FVector2D(2.0, 4.0);
	// 내밀다 발견·피격하는 것이 이 행동의 일부다. 끝낼지는 스스로 정한다.
	bInterruptibleByUrgentEvents = false;
}

bool UPDRangedTactic_CoverFight::IsNearSpot(const APDRangedEnemy& Body) const
{
	return FVector::DistSquared2D(Body.GetNavAgentLocation(), Spot) <= FMath::Square(NearSpotDistance);
}

float UPDRangedTactic_CoverFight::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	const APDRangedEnemy* Body = GetBody(Brain);
	if (!Body || !Body->UsesTacticalFireControl() || !S.bHasThreat) return 0.0f;
	// 하는 중에는 내민 자리도 엄폐에 있는 것으로 본다. 숨은 자리가 드러났는지는 Tick이 따진다.
	const bool bActive = Brain.GetActiveOption() == this;
	if (bActive ? (bAbandon || !IsNearSpot(*Body)) : !S.bInCover) return 0.0f;
	const bool bFresh = S.bThreatSpotted || S.SinceThreatInfo < StaleInfoSeconds || S.SinceShotAt < StaleInfoSeconds;
	if (!bFresh) return 0.0f;
	// 교전 흔적(보았거나 맞았거나) 없이 소리만 들었으면 엄폐에 붙어 있지 않는다.
	if (!S.bThreatHasAttacked && !S.bThreatEverSeen && S.AlertLevel < 0.6f) return 0.0f;
	float Score = S.bThreatSpotted ? SpottedScore : BaseScore;
	if (S.IsUnderFire(3.0f)) Score += UnderFireBonus;
	// 보이지도 않고 쏘지도 않는 위협이면, 정보가 오래될수록 이 엄폐에 붙어 있을 까닭이 줄어든다.
	else if (!S.bThreatSpotted)
	{
		Score *= FMath::Lerp(1.0f, QuietScoreScale, Ramp(S.SinceThreatInfo, QuietFadeSeconds.X, QuietFadeSeconds.Y));
	}
	if (S.bReloading || S.MagazineRatio < ReloadBelowRatio) Score += 0.05f;
	return Score;
}

void UPDRangedTactic_CoverFight::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	MoveId = FAIRequestID::InvalidRequest;
	bAbandon = false;
	bHasLastPeek = false;
	EmptyPeekCount = 0;
	HitsWhilePeeking = 0;
	if (!AI || !Body) { bAbandon = true; return; }
	const FPDRangedSituation& S = AI->GetSituation();
	Spot = Body->GetNavAgentLocation();
	Cover = PDRangedPositionQuery::EvaluateCover(*Body, Spot, GetThreatEye(S), S.Threat.Get(), true, S.GetCoverSpread());
	if (!Cover.IsHidden())
	{
		// 시야 갱신 주기 사이에 상황이 바뀌었다. 다음 판단에 맡긴다.
		bAbandon = true;
		Detail = TEXT("not covered");
		return;
	}
	StayRemaining = RandomIn(MaxStaySeconds);
	EmptyPeekLimit = FMath::RandRange(FMath::Min(EmptyPeeks.X, EmptyPeeks.Y), FMath::Max(EmptyPeeks.X, EmptyPeeks.Y));
	Body->SetCombatAiming(true);
	// 낮은 엄폐 너머로 서서 쏘던 중이면 굳이 숨었다 나오지 않고 내민 상태에서 시작한다.
	if (S.bThreatSpotted && S.bHasFireLine && !Body->bIsCrouched && Cover.bCanPeekStand)
	{
		Phase = EPhase::Peek;
		CurrentPeek = PDRangedPositionQuery::EPeek::Stand;
		PhaseElapsed = 0.0f;
		bSawThreat = true;
		PhaseRemaining = RandomIn(PeekFireSeconds);
		AI->LookAtActor(S.Threat.Get());
		AI->SetFireOrder(FPDRangedFireOrder::Engage(true));
		Detail = TEXT("peek up");
		return;
	}
	StartHide(*AI, *Body, true);
}

void UPDRangedTactic_CoverFight::StartHide(APDRangedEnemyController& AI, APDRangedEnemy& Body, const bool bShort)
{
	const FPDRangedSituation& S = AI.GetSituation();
	Phase = EPhase::Hide;
	PhaseElapsed = 0.0f;
	ExposedSeconds = 0.0f;
	bReloadRequested = false;
	// 낮은 엄폐는 웅크려야 가려진다. 벽 뒤에서는 선 채로 기다린다(옆으로 내밀 때 선 눈높이로 본다).
	Body.SetCrouchStance(Cover.bHiddenCrouched);
	AI.LookAtPoint(S.ThreatLocation + FVector(0.0f, 0.0f, 50.0f));
	AI.SetFireOrder(FPDRangedFireOrder::Hold());
	PhaseRemaining = RandomIn(S.IsUnderFire(2.0f) ? HideSecondsUnderFire : HideSeconds);
	if (bShort) PhaseRemaining *= 0.5f;
	Detail = TEXT("hiding");
}

bool UPDRangedTactic_CoverFight::StartPeek(APDRangedEnemyController& AI, APDRangedEnemy& Body)
{
	using PDRangedPositionQuery::EPeek;
	const FPDRangedSituation& S = AI.GetSituation();
	EPeek Choices[3];
	float Weights[3];
	int32 Count = 0;
	float Total = 0.0f;
	for (const EPeek Peek : {EPeek::Stand, EPeek::Left, EPeek::Right})
	{
		if (!Cover.CanPeek(Peek)) continue;
		// 같은 곳으로 계속 나오면 읽힌다. 지난번과 다른 쪽을 더 자주 고른다.
		const float PeekWeight = bHasLastPeek && Peek == LastPeek ? SameSideWeight : 1.0f;
		Choices[Count] = Peek;
		Weights[Count] = PeekWeight;
		Total += PeekWeight;
		++Count;
	}
	if (Count == 0) return false;
	CurrentPeek = Choices[Count - 1];
	float Roll = FMath::FRand() * Total;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		Roll -= Weights[Index];
		if (Roll <= 0.0f) { CurrentPeek = Choices[Index]; break; }
	}
	Phase = EPhase::Peek;
	PhaseElapsed = 0.0f;
	bSawThreat = false;
	PhaseRemaining = RandomIn(PeekLookSeconds);
	// 사라진 자리를 겨누고 나간다. 보이는 위협은 쏘고, 그 근처에 나타나면 짧은 반응으로 쏜다.
	const FVector Point = S.ThreatLocation + FVector(0.0f, 0.0f, 50.0f);
	if (S.bThreatSpotted) AI.LookAtActor(S.Threat.Get());
	else AI.LookAtPoint(Point);
	AI.SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Ambush, Point));
	if (CurrentPeek == EPeek::Stand)
	{
		Body.SetCrouchStance(false);
		Detail = TEXT("peek up");
		return true;
	}
	MoveId = AI.MoveToPoint(CurrentPeek == EPeek::Left ? Cover.PeekLeft : Cover.PeekRight, 20.0f, EPDRangedMovePace::Walk);
	Detail = CurrentPeek == EPeek::Left ? TEXT("peek left") : TEXT("peek right");
	return true;
}

void UPDRangedTactic_CoverFight::StartReturn(APDRangedEnemyController& AI, APDRangedEnemy& Body)
{
	EmptyPeekCount = bSawThreat ? 0 : EmptyPeekCount + 1;
	LastPeek = CurrentPeek;
	bHasLastPeek = true;
	if (CurrentPeek == PDRangedPositionQuery::EPeek::Stand)
	{
		StartHide(AI, Body, false);
		return;
	}
	Phase = EPhase::Return;
	PhaseElapsed = 0.0f;
	AI.SetFireOrder(FPDRangedFireOrder::Hold());
	MoveId = AI.MoveToPoint(Spot, 20.0f, EPDRangedMovePace::Jog);
	if (!AI.IsMoveActive(MoveId)) { StartHide(AI, Body, false); return; }
	Detail = TEXT("ducking back");
}

EPDAIOptionStatus UPDRangedTactic_CoverFight::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	if (!AI || !Body || bAbandon) return EPDAIOptionStatus::Finished;
	const FPDRangedSituation& S = AI->GetSituation();
	PhaseElapsed += DeltaSeconds;
	StayRemaining -= DeltaSeconds;
	switch (Phase)
	{
	case EPhase::Hide:
	{
		// 숨어 있는데 맞았거나 숨은 자리가 계속 드러나 있으면 측면을 잡혔다. 이 엄폐를 버린다.
		if (S.SinceDamaged < PhaseElapsed)
		{
			bAbandon = true;
			Detail = TEXT("flanked");
			return EPDAIOptionStatus::Finished;
		}
		ExposedSeconds = S.bInCover ? 0.0f : ExposedSeconds + DeltaSeconds;
		if (ExposedSeconds > ExposedToleranceSeconds)
		{
			bAbandon = true;
			Detail = TEXT("exposed");
			return EPDAIOptionStatus::Finished;
		}
		if (!bReloadRequested && PhaseElapsed > 0.3f && !S.bReloading && S.MagazineRatio < ReloadBelowRatio)
		{
			bReloadRequested = true;
			if (UPDAIWeaponControlComponent* Weapon = Body->GetAIWeaponControl()) Weapon->TryReload();
			PhaseRemaining = FMath::Max(PhaseRemaining, 0.5f);
			Detail = TEXT("reloading");
		}
		// 재장전 중에는 내밀지 않는다.
		if (S.bReloading) PhaseRemaining = FMath::Max(PhaseRemaining, 0.3f);
		PhaseRemaining -= DeltaSeconds;
		if (PhaseRemaining > 0.0f) break;
		if (EmptyPeekCount >= EmptyPeekLimit || HitsWhilePeeking >= MaxHitsWhilePeeking || StayRemaining <= 0.0f)
		{
			Detail = TEXT("leaving");
			return EPDAIOptionStatus::Finished;
		}
		if (!StartPeek(*AI, *Body))
		{
			// 숨기만 하는 자리다(내밀 곳이 없다). 숨 고른 뒤 다른 행동에 맡긴다.
			Detail = TEXT("blind cover");
			return EPDAIOptionStatus::Finished;
		}
		break;
	}
	case EPhase::Peek:
	{
		if (S.bThreatSpotted)
		{
			if (!bSawThreat)
			{
				bSawThreat = true;
				PhaseRemaining = RandomIn(PeekFireSeconds);
			}
			if (AI->GetFocusActor() != S.Threat.Get()) AI->LookAtActor(S.Threat.Get());
		}
		// 내민 사이에 맞았거나 탄창이 비면 바로 숨는다.
		if (S.SinceDamaged < PhaseElapsed)
		{
			++HitsWhilePeeking;
			StartReturn(*AI, *Body);
			break;
		}
		if (S.bReloading || S.MagazineRatio <= 0.0f)
		{
			StartReturn(*AI, *Body);
			break;
		}
		// 옆으로 나가는 중에는 머무는 시간을 세지 않는다.
		if (CurrentPeek != PDRangedPositionQuery::EPeek::Stand && AI->IsMoveActive(MoveId) && PhaseElapsed < StepTimeoutSeconds) break;
		PhaseRemaining -= DeltaSeconds;
		if (PhaseRemaining <= 0.0f) StartReturn(*AI, *Body);
		break;
	}
	case EPhase::Return:
		if (!AI->IsMoveActive(MoveId) || PhaseElapsed > StepTimeoutSeconds) StartHide(*AI, *Body, false);
		break;
	}
	return EPDAIOptionStatus::Running;
}

void UPDRangedTactic_CoverFight::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain)) StopOwnMove(*AI, MoveId);
}
