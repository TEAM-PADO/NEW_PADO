#include "PDRangedTactic_Suppress.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"
#include "PADO/AI/RangedEnemy/PDAIRangedAttackAbility.h"
#include "PADO/AI/RangedEnemy/PDRangedPositionQuery.h"
#include "Engine/World.h"

namespace
{
	/** 겨누는 높이: 숨은 사람의 가슴 높이쯤. */
	const FVector AimOffset(0.0f, 0.0f, 60.0f);
}

UPDRangedTactic_Suppress::UPDRangedTactic_Suppress()
{
	Inertia = 0.1f;
	CommitSeconds = FVector2D(1.5, 2.5);
	CooldownSeconds = FVector2D(4.0, 8.0);
}

bool UPDRangedTactic_Suppress::GetSuppressPoint(const FPDRangedSituation& S, FVector& OutPoint) const
{
	const bool bSeenFresh = S.bThreatEverSeen && S.SinceThreatSeen <= FreshInfoSeconds;
	// 추정 위치는 오차 원 안의 점이다. 오차가 작을 때만 그쪽을 쏜다.
	const bool bEstimateGood = S.SinceThreatInfo <= FreshInfoSeconds && S.ThreatError <= MaxEstimateError;
	// 직접 본 뒤에 더 새롭고 정확한 정보(동료 알림 등)가 들어왔으면 그쪽을 쏜다.
	if (bEstimateGood && (!bSeenFresh || S.SinceThreatInfo + 0.5f < S.SinceThreatSeen))
	{
		OutPoint = S.ThreatLocation + AimOffset;
		return true;
	}
	// 아니면 내가 마지막으로 본 자리(그 사람이 숨은 곳)를 쏜다.
	if (bSeenFresh)
	{
		OutPoint = S.ThreatLastSeenLocation + AimOffset;
		return true;
	}
	return false;
}

UPDRangedTactic_Suppress::ELine UPDRangedTactic_Suppress::CheckLine(const APDRangedEnemy& Body, const FPDRangedSituation& S,
	const FVector& Point) const
{
	FVector Eye;
	FRotator Rotation;
	Body.GetActorEyesViewPoint(Eye, Rotation);
	// 벽에 막히는지는 아군 몸을 빼고 본다(아군은 따로, 비키면 되는 것으로 본다).
	TArray<FVector> Friends;
	TArray<const AActor*> FriendActors;
	PDRangedPositionQuery::GatherFriendlyLinePoints(Body, S.Threat.Get(), Friends, &FriendActors);
	// 그 사람이 숨은 엄폐물에 맞는 것은 괜찮다(고개를 내밀지 못하게 하는 것이 목적이다). 내 앞을 쏘는 것은 아니다.
	if (!PDRangedPositionQuery::CanShootPoint(Body, Eye, Point, CoverHitRadius, S.Threat.Get(), FriendActors)) return ELine::Blocked;
	const FPDAllyLineClearance& Clearance = UPDAIRangedAttackAbility::GetAllyLineClearanceFor(Body);
	return PDRangedPositionQuery::IsLineNearPoints(Eye, Point, Friends, Clearance.Clearance, Clearance.ClearancePerMeter, Clearance.Overshoot)
		? ELine::AllyInLine : ELine::Clear;
}

float UPDRangedTactic_Suppress::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	const APDRangedEnemy* Body = GetBody(Brain);
	const APDRangedEnemyController* AI = GetAI(Brain);
	if (!Body || !AI || !Body->UsesTacticalFireControl() || !S.bHasThreat || S.bThreatSpotted || !S.bHasWeapon) return 0.0f;
	if (S.bReloading || S.MagazineRatio <= 0.0f) return 0.0f;
	const bool bActive = Brain.GetActiveOption() == this;
	// 하는 중이면 동료가 잠깐 멈춘 것과 사선은 Tick이 판단한다(각을 찾아 옮기는 도중에는 지나는 자리의 사선을 보지 않는다).
	if (!bActive && CountAlliesClosingIn(*AI, S.Threat.Get()) == 0) return 0.0f;
	FVector Point;
	if (!GetSuppressPoint(S, Point)) return 0.0f;
	if (bActive) return BaseScore;
	// 사선에 아군만 걸렸으면 각이 나오는 자리로 옮겨 쏜다(Begin). 벽에 막히면 여기서는 쏠 수 없다.
	return CheckLine(*Body, S, Point) == ELine::Blocked ? 0.0f : BaseScore;
}

void UPDRangedTactic_Suppress::AimAt(APDRangedEnemyController& AI, const FVector& Point)
{
	AimPoint = Point;
	AI.LookAtPoint(Point);
	AI.SetFireOrder(FPDRangedFireOrder::At(EPDRangedFireMode::Suppress, Point));
}

void UPDRangedTactic_Suppress::Begin(UPDAIUtilityBrainComponent& Brain)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	APDRangedEnemy* Body = GetBody(Brain);
	Remaining = RandomIn(SuppressSeconds);
	NoAllySeconds = 0.0f;
	AllyBlockedSeconds = 0.0f;
	MoveSeconds = 0.0f;
	Repositions = 0;
	bMoving = false;
	bGiveUp = false;
	MoveId = FAIRequestID::InvalidRequest;
	if (!AI || !Body) return;
	const FPDRangedSituation& S = AI->GetSituation();
	AI->StopMovement();
	// 낮은 엄폐 뒤에 웅크려 있었으면 일어서서 그 너머로 쏜다.
	if (S.bCoverNeedsCrouch) Body->SetCrouchStance(false);
	Body->SetCombatAiming(true);
	FVector Point;
	if (!GetSuppressPoint(S, Point)) Point = S.ThreatLastSeenLocation + AimOffset;
	AimAt(*AI, Point);
	AI->SetSquadRole(EPDRangedSquadRole::Suppress, S.Threat.Get(), Point - AimOffset);
	Detail = TEXT("suppressing");
	// 시작할 때부터 사선에 아군이 있으면 바로 각이 나오는 자리를 찾는다.
	if (CheckLine(*Body, S, Point) == ELine::AllyInLine && !StartReposition(*AI, *Body, S)) bGiveUp = true;
}

bool UPDRangedTactic_Suppress::StartReposition(APDRangedEnemyController& AI, APDRangedEnemy& Body, const FPDRangedSituation& S)
{
	if (Repositions >= MaxRepositions)
	{
		Detail = TEXT("no angle");
		return false;
	}
	PDRangedPositionQuery::FRequest Request = MakeRequest(Body, S, PDRangedPositionQuery::EGoal::FireAtPoint);
	Request.ThreatEye = AimPoint;
	Request.ThreatSpread = 0.0f;
	Request.MinDistance = RepositionDistance.X;
	Request.MaxDistance = RepositionDistance.Y;
	Request.Samples = 16;
	Request.PointHitRadius = CoverHitRadius;
	PDRangedPositionQuery::GatherFriendlyLinePoints(Body, S.Threat.Get(), Request.LinePoints, &Request.IgnoredActors);
	const FPDAllyLineClearance& Clearance = UPDAIRangedAttackAbility::GetAllyLineClearanceFor(Body);
	Request.LineClearance = Clearance.Clearance;
	Request.LineClearancePerMeter = Clearance.ClearancePerMeter;
	Request.LineOvershoot = Clearance.Overshoot;
	PDRangedPositionQuery::FResult Result;
	if (!PDRangedPositionQuery::Find(Request, Result))
	{
		Detail = TEXT("no angle");
		return false;
	}
	// 선 채로 쏘는 자리다. 가는 동안에도 그쪽을 겨누고, 사선이 트이면(사격 능력이 아군을 본다) 쏜다.
	Body.SetCrouchStance(false);
	MoveId = AI.MoveToPoint(Result.Location, 40.0f, EPDRangedMovePace::Jog);
	if (!MoveId.IsValid())
	{
		Detail = TEXT("no angle");
		return false;
	}
	AI.LookAtPoint(AimPoint);
	bMoving = true;
	MoveSeconds = 0.0f;
	AllyBlockedSeconds = 0.0f;
	++Repositions;
	Detail = TEXT("moving for angle");
	return true;
}

EPDAIOptionStatus UPDRangedTactic_Suppress::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	if (!AI) return EPDAIOptionStatus::Finished;
	APDRangedEnemy* Body = GetBody(Brain);
	const FPDRangedSituation& S = AI->GetSituation();
	if (!Body || bGiveUp || !S.bHasThreat || S.bReloading || S.MagazineRatio <= 0.0f) return EPDAIOptionStatus::Finished;
	// 동료가 더는 다가가지 않으면 쏠 까닭이 없다.
	NoAllySeconds = CountAlliesClosingIn(*AI, S.Threat.Get()) > 0 ? 0.0f : NoAllySeconds + DeltaSeconds;
	if (NoAllySeconds > NoAllyToleranceSeconds) return EPDAIOptionStatus::Finished;
	// 쏠 곳의 정보가 오래되면 그만둔다. 새 정보로 쏠 곳이 옮겨 가면 그쪽을 쏜다.
	FVector NewPoint;
	if (!GetSuppressPoint(S, NewPoint)) return EPDAIOptionStatus::Finished;
	if (FVector::DistSquared(NewPoint, AimPoint) > FMath::Square(200.0f)) AimAt(*AI, NewPoint);

	// 각이 나오는 자리로 가는 중이면 도착(또는 시간 초과)을 기다린 뒤 그 자리에서 다시 본다.
	if (bMoving)
	{
		MoveSeconds += DeltaSeconds;
		if (AI->IsMoveActive(MoveId) && MoveSeconds < RepositionTimeoutSeconds) return EPDAIOptionStatus::Running;
		StopOwnMove(*AI, MoveId);
		bMoving = false;
		Detail = TEXT("suppressing");
	}

	switch (CheckLine(*Body, S, AimPoint))
	{
	case ELine::Blocked:
		// 새 정보로 쏠 곳이 옮겨 가 벽에 막혔다. 여기서는 쏠 수 없다.
		return EPDAIOptionStatus::Finished;
	case ELine::AllyInLine:
		// 잠깐 지나가는 아군은 기다리고(사격 능력도 쏘지 않는다), 계속 막히면 각이 나오는 자리로 옮긴다.
		AllyBlockedSeconds += DeltaSeconds;
		Detail = TEXT("ally in line");
		if (AllyBlockedSeconds > AllyBlockWaitSeconds && !StartReposition(*AI, *Body, S)) return EPDAIOptionStatus::Finished;
		return EPDAIOptionStatus::Running;
	case ELine::Clear:
		break;
	}
	AllyBlockedSeconds = 0.0f;
	Detail = TEXT("suppressing");
	Remaining -= DeltaSeconds;
	return Remaining > 0.0f ? EPDAIOptionStatus::Running : EPDAIOptionStatus::Finished;
}

void UPDRangedTactic_Suppress::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain))
	{
		StopOwnMove(*AI, MoveId);
		bMoving = false;
		AI->ClearSquadRole();
		AI->SetFireOrder(FPDRangedFireOrder::Hold());
	}
}
