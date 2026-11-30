#include "PDRangedTactic_Suppress.h"

#include "PADO/AI/Components/PDAIUtilityBrainComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"
#include "Engine/World.h"

namespace
{
	/** 총알 판정 채널(프로젝트 설정의 Weapon). */
	constexpr ECollisionChannel WeaponChannel = ECC_GameTraceChannel1;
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

bool UPDRangedTactic_Suppress::CanSuppress(const APDRangedEnemy& Body, const FPDRangedSituation& S, const FVector& Point) const
{
	const UWorld* World = Body.GetWorld();
	if (!World) return false;
	FVector Eye;
	FRotator Rotation;
	Body.GetActorEyesViewPoint(Eye, Rotation);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDRangedSuppress), true, &Body);
	TArray<AActor*> Attached;
	Body.GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	if (const AActor* Threat = S.Threat.Get()) Params.AddIgnoredActor(Threat);
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, Eye, Point, WeaponChannel, Params)) return true;
	// 그 사람이 숨은 엄폐물에 맞는 것은 괜찮다(고개를 내밀지 못하게 하는 것이 목적이다). 내 앞을 쏘는 것은 아니다.
	return FVector::DistSquared(Hit.ImpactPoint, Point) <= FMath::Square(CoverHitRadius);
}

float UPDRangedTactic_Suppress::Score(const UPDAIUtilityBrainComponent& Brain) const
{
	const FPDRangedSituation& S = GetSituation(Brain);
	const APDRangedEnemy* Body = GetBody(Brain);
	const APDRangedEnemyController* AI = GetAI(Brain);
	if (!Body || !AI || !Body->UsesTacticalFireControl() || !S.bHasThreat || S.bThreatSpotted || !S.bHasWeapon) return 0.0f;
	if (S.bReloading || S.MagazineRatio <= 0.0f) return 0.0f;
	// 하는 중이면 동료가 잠깐 멈춘 것은 Tick이 판단한다.
	if (Brain.GetActiveOption() != this && CountAlliesClosingIn(*AI, S.Threat.Get()) == 0) return 0.0f;
	FVector Point;
	if (!GetSuppressPoint(S, Point) || !CanSuppress(*Body, S, Point)) return 0.0f;
	return BaseScore;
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
}

EPDAIOptionStatus UPDRangedTactic_Suppress::Tick(UPDAIUtilityBrainComponent& Brain, const float DeltaSeconds)
{
	APDRangedEnemyController* AI = GetAI(Brain);
	if (!AI) return EPDAIOptionStatus::Finished;
	const FPDRangedSituation& S = AI->GetSituation();
	if (!S.bHasThreat || S.bReloading || S.MagazineRatio <= 0.0f) return EPDAIOptionStatus::Finished;
	// 동료가 더는 다가가지 않으면 쏠 까닭이 없다.
	NoAllySeconds = CountAlliesClosingIn(*AI, S.Threat.Get()) > 0 ? 0.0f : NoAllySeconds + DeltaSeconds;
	if (NoAllySeconds > NoAllyToleranceSeconds) return EPDAIOptionStatus::Finished;
	// 쏠 곳의 정보가 오래되면 그만둔다. 새 정보로 쏠 곳이 옮겨 가면 그쪽을 쏜다.
	FVector NewPoint;
	if (!GetSuppressPoint(S, NewPoint)) return EPDAIOptionStatus::Finished;
	if (FVector::DistSquared(NewPoint, AimPoint) > FMath::Square(200.0f)) AimAt(*AI, NewPoint);
	Remaining -= DeltaSeconds;
	return Remaining > 0.0f ? EPDAIOptionStatus::Running : EPDAIOptionStatus::Finished;
}

void UPDRangedTactic_Suppress::End(UPDAIUtilityBrainComponent& Brain)
{
	if (APDRangedEnemyController* AI = GetAI(Brain))
	{
		AI->ClearSquadRole();
		AI->SetFireOrder(FPDRangedFireOrder::Hold());
	}
}
