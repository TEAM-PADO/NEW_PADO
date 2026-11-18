#include "PDRangedEnemyController.h"
#include "AI/PDAIAim.h"
#include "PDRangedEnemy.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "PADO/AI/Components/PDAISearchSweepComponent.h"
#include "PDAICoverPoint.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Targeting/PDAimLineTraceTargeting.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "Perception/AISenseConfig_Sight.h"
#include "AIHelpers.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "EnvironmentQuery/EnvQueryManager.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Navigation/PathFollowingComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"

namespace
{
	TAutoConsoleVariable<int32> CVarCoverDebug(TEXT("pd.AI.CoverDebug"), 0,
		TEXT("Cover search diagnostics: 0=off, 1=summary + held-cover exposure, 2=each rejected candidate with failing probe, ")
		TEXT("3=also draw all 6 cover probes and their traces (no early exit)."));

	const UPDAimLineTraceTargeting* GetHeldShotTargeting(const APDRangedEnemy& Enemy)
	{
		const UPDHeldItemComponent* HeldItems = Enemy.GetHeldItemComponent();
		const APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
		const UPDItemDefinition* Definition = IsValid(Item) ? Item->GetItemDefinition() : nullptr;
		const UPDFireActionDefinition* Fire = Definition ? Cast<UPDFireActionDefinition>(Definition->UseAction) : nullptr;
		return Fire ? Cast<UPDAimLineTraceTargeting>(Fire->ActionTargeting) : nullptr;
	}

	ECollisionChannel GetHeldShotChannel(const APDRangedEnemy& Enemy)
	{
		const UPDAimLineTraceTargeting* Targeting = GetHeldShotTargeting(Enemy);
		return Targeting ? UEngineTypes::ConvertToCollisionChannel(Targeting->ShotTraceChannel.GetValue())
			: PDCollisionChannel::Weapon;
	}
}

APDRangedEnemyController::APDRangedEnemyController()
{
	StateTreeAI = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTreeAI"));
	StateTreeAI->SetStartLogicAutomatically(false);
	Perception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerception"));
	TargetSensing = CreateDefaultSubobject<UPDAITargetSensingComponent>(TEXT("TargetSensing"));
	SearchSweep = CreateDefaultSubobject<UPDAISearchSweepComponent>(TEXT("SearchSweep"));
	Perception->OnTargetPerceptionUpdated.AddDynamic(this, &APDRangedEnemyController::OnTargetPerceptionUpdated);
	// 웅크림 캡슐(반높이 40)에 맞춘 대표 위치. 무릎은 앞으로 접혀 몸통 가까이 올라오고 좌우로 벌어진다.
	CrouchingCoverProbes.ElbowHeightRatio = 0.55f;
	CrouchingCoverProbes.KneeHeightRatio = 0.45f;
	CrouchingCoverProbes.KneeHalfWidthCm = 25.0f;
}

void APDRangedEnemyController::SetShotSpread(const float HalfAngleDegrees)
{
	SetShotSpread(HalfAngleDegrees, GetPawn() && CurrentTarget ? PDAIAim::SelectBone(*GetPawn(), *CurrentTarget) : NAME_None);
}

void APDRangedEnemyController::SetShotSpread(const float HalfAngleDegrees, const FName AimBone)
{
	WarningShotTarget.Reset();
	ShotAimTarget = CurrentTarget;
	ShotAimBone = AimBone;
	ShotSpreadHalfAngle = FMath::Clamp(HalfAngleDegrees, 0.0f, 45.0f);
}

void APDRangedEnemyController::SetWarningShotAim(AActor* Target, const float MissAngleDegrees, const float ClearanceCm)
{
	ShotAimTarget.Reset();
	ShotSpreadHalfAngle = 0.0f;
	WarningShotTarget = Target;
	WarningShotMissAngle = FMath::Clamp(MissAngleDegrees, 0.0f, 89.0f);
	WarningShotClearance = FMath::Max(0.0f, ClearanceCm);
}

void APDRangedEnemyController::ClearShotAim()
{
	ShotAimTarget.Reset();
	ShotSpreadHalfAngle = 0.0f;
	WarningShotTarget.Reset();
}

void APDRangedEnemyController::GetPlayerViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	Super::GetPlayerViewPoint(OutLocation, OutRotation);
	if (const AActor* Target = WarningShotTarget.Get())
	{
		// 머리 꼭대기 위로, 거리에 비례한 각도 여유(무기 퍼짐 포함)와 총구 높이 차이만큼 띄운 점을 겨눈다.
		float Radius = 0.0f;
		float HalfHeight = 0.0f;
		Target->GetSimpleCollisionCylinder(Radius, HalfHeight);
		const FVector Center = Target->GetActorLocation();
		const float Distance = FVector::Dist(OutLocation, Center);
		const float Lift = HalfHeight + Radius + WarningShotClearance +
			Distance * FMath::Tan(FMath::DegreesToRadians(WarningShotMissAngle));
		OutRotation = (Center + FVector::UpVector * Lift - OutLocation).Rotation();
		return;
	}
	if (const AActor* Target = ShotAimTarget.Get())
		OutRotation = (PDAIAim::GetPoint(*Target, ShotAimBone) - OutLocation).Rotation();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	const float Spread = FMath::Clamp(ShotSpreadHalfAngle + (Enemy ? Enemy->GetHitAimPunchSpreadDegrees() : 0.0f), 0.0f, 45.0f);
	if (Spread > 0.0f)
	{
		// 매 발 현재 추가 퍼짐을 읽어 연발 도중의 피격도 반영한다. 지각/몸 회전은 바꾸지 않는다.
		OutRotation = FMath::VRandCone(OutRotation.Vector(), FMath::DegreesToRadians(Spread)).Rotation();
	}
}

FVector APDRangedEnemyController::GetFocalPointOnActor(const AActor* Actor) const
{
	if (Actor && Actor == CurrentTarget)
		return PDAIAim::GetPoint(*Actor, Actor == ShotAimTarget.Get() ? ShotAimBone : NAME_None);
	return Super::GetFocalPointOnActor(Actor);
}

void APDRangedEnemyController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(InPawn))
	{
		Enemy->OnEnemyDied.AddDynamic(this, &APDRangedEnemyController::OnControlledEnemyDied);
		StateTreeAI->StartLogic();
		GetWorldTimerManager().SetTimer(TargetRefreshTimer, this, &APDRangedEnemyController::SelectVisibleTarget, 0.25f, true);
	}
}

void APDRangedEnemyController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ResetHitCoverSearch();
	ResetCombatCover();
	GetWorldTimerManager().ClearTimer(TargetRefreshTimer);
	EndInvestigationScan();
	EndSearchSweep();
	EndCombatFocus();
	ResetAllyAlertResponse();
	Super::EndPlay(EndPlayReason);
}

void APDRangedEnemyController::OnUnPossess()
{
	if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn()))
	{
		Enemy->OnEnemyDied.RemoveDynamic(this, &APDRangedEnemyController::OnControlledEnemyDied);
		Enemy->StopAttack();
		Enemy->SetCoverHold(false);
	}
	// 빙의가 풀리기 전에 수색 속도를 원래 몸에 되돌린다.
	EndSearchSweep();
	ResetHitCoverSearch();
	ResetCombatCover();
	NextCoverQueryTime = 0.0;
	EndCombatFocus();
	bCoverRefreshRequested = false;
	ActiveCoverCycle.Reset();
	GetWorldTimerManager().ClearTimer(TargetRefreshTimer);
	StopMovement();
	CurrentTarget = nullptr;
	bHasHitDirectionToInvestigate = false;
	TargetSensing->ClearNoise();
	TargetSensing->ClearLastSeen();
	ResetAllyAlertResponse();
	Super::OnUnPossess();
}

bool APDRangedEnemyController::HasSelectedCover() const
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	return Enemy && Enemy->IsAlive() && !Enemy->IsCoverFallbackActive() && CoverSearchStatus == EPDAICoverSearchStatus::Ready
		&& IsValid(CurrentTarget) && CombatReservation.IsSet();
}

float APDRangedEnemyController::GetCoverReservationRadius() const
{
	const ACharacter* ControlledCharacter = Cast<ACharacter>(GetPawn());
	return (ControlledCharacter ? ControlledCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius() : 35.0f)
		+ FMath::Max(0.0f, CoverReservationPaddingCm);
}

bool APDRangedEnemyController::IsCoverAvailable(const FPDAICoverSelection& Cover) const
{
	// 서버 게임 스레드에서 검사와 예약을 함께 처리한다. 월드별 컨트롤러를 조회하므로 PIE 월드가 섞이지 않는다.
	for (TActorIterator<APDRangedEnemyController> It(GetWorld()); It; ++It)
	{
		const APDRangedEnemyController* Other = *It;
		const APDRangedEnemy* OtherEnemy = Cast<APDRangedEnemy>(Other->GetPawn());
		if (Other == this || !OtherEnemy || !OtherEnemy->IsAlive() || Other->IsActorBeingDestroyed()) continue;
		const float DistanceSquared = FMath::Square(GetCoverReservationRadius() + Other->GetCoverReservationRadius());
		const auto Overlaps = [&Cover, DistanceSquared](const TOptional<FPDAICoverSelection>& Reservation)
		{
			if (!Reservation.IsSet()) return false;
			const FPDAICoverSelection& OtherCover = Reservation.GetValue();
			return FVector::DistSquared(Cover.HideLocation, OtherCover.HideLocation) < DistanceSquared
				|| FVector::DistSquared(Cover.HideLocation, OtherCover.FireLocation) < DistanceSquared
				|| FVector::DistSquared(Cover.FireLocation, OtherCover.HideLocation) < DistanceSquared
				|| FVector::DistSquared(Cover.FireLocation, OtherCover.FireLocation) < DistanceSquared;
		};
		if (Overlaps(Other->CombatReservation) || Overlaps(Other->HitReservation)) return false;
	}
	return true;
}

bool APDRangedEnemyController::TryReserveCover(const FPDAICoverSelection& Cover, const bool bHitCover)
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !Enemy || !Enemy->IsAlive() || !IsCoverAvailable(Cover)) return false;
	(bHitCover ? HitReservation : CombatReservation) = Cover;
	return true;
}

void APDRangedEnemyController::ResetCombatCover()
{
	GetWorldTimerManager().ClearTimer(CombatCoverQueryTimer);
	const int32 PreviousQueryID = CoverQueryID;
	CoverQueryID = INDEX_NONE;
	CoverQueryTarget.Reset();
	CoverSearchStatus = EPDAICoverSearchStatus::Idle;
	SelectedCover = FPDAICoverSelection();
	CombatReservation.Reset();
	CombatCoverHold.Reset();
	++CoverRevision;
	if (PreviousQueryID != INDEX_NONE)
	{
		if (UEnvQueryManager* Manager = UEnvQueryManager::GetCurrent(GetWorld())) Manager->AbortQuery(PreviousQueryID);
	}
}

uint32 APDRangedEnemyController::BeginCoverCycle()
{
	if (HasSelectedCover()) ActiveCoverCycle = CoverRevision;
	return CoverRevision;
}

bool APDRangedEnemyController::IsCoverCycleCurrent(const uint32 Revision) const
{
	return ActiveCoverCycle.IsSet() && ActiveCoverCycle.GetValue() == Revision
		&& Revision == CoverRevision && HasSelectedCover();
}

void APDRangedEnemyController::FinishCoverCycle(const uint32 Revision)
{
	if (!ActiveCoverCycle.IsSet() || ActiveCoverCycle.GetValue() != Revision) return;
	ActiveCoverCycle.Reset();
	StopMovement();
	if (Revision == CoverRevision)
	{
		ResetCombatCover();
		CoverSearchStatus = EPDAICoverSearchStatus::Failed;
	}
}

void APDRangedEnemyController::RefreshSelectedCover()
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !Enemy || !Enemy->IsAlive()) return;
	// 표적 무효화·예약 상실은 즉시 해제한다. 위협 사선 노출만 짧게 유예해 가장자리에서 반복 재탐색하지 않는다.
	if (CoverSearchStatus == EPDAICoverSearchStatus::Ready &&
		(!IsValid(CurrentTarget) || !CombatReservation.IsSet() || !IsHeldCoverStillHidden(SelectedCover,
			TargetSensing->GetLastSeenEyeLocation(), CurrentTarget, CombatCoverHold, TEXT("CombatCover"))))
	{
		UE_CLOG(CVarCoverDebug.GetValueOnGameThread() > 0 && (!IsValid(CurrentTarget) || !CombatReservation.IsSet()), LogTemp, Log,
			TEXT("[CoverHold] %s CombatCover invalidated: %s"), *GetName(),
			!IsValid(CurrentTarget) ? TEXT("target invalid") : TEXT("reservation lost"));
		ResetCombatCover();
		CoverSearchStatus = EPDAICoverSearchStatus::Failed;
		bCoverRefreshRequested = IsValid(CurrentTarget);
		StopMovement();
		if (ActiveCoverCycle.IsSet()) Enemy->SetCoverHold(true);
		OnDecisionChanged.Broadcast();
	}
	if (HitCoverSearchStatus == EPDAICoverSearchStatus::Ready &&
		(!HitReservation.IsSet() || !IsHeldCoverStillHidden(SelectedHitCover, HitThreatEyeLocation,
			HitThreatActor.Get(), HitCoverHold, TEXT("HitCover"))))
	{
		UE_CLOG(CVarCoverDebug.GetValueOnGameThread() > 0 && !HitReservation.IsSet(), LogTemp, Log,
			TEXT("[CoverHold] %s HitCover invalidated: reservation lost"), *GetName());
		StopMovement();
		FailHitCoverResponse();
	}
}

bool APDRangedEnemyController::FindCoverRoute(const FVector& From, const FVector& To, TArray<FVector>& OutPoints) const
{
	OutPoints.Reset();
	if (From.Equals(To, 1.0f))
	{
		OutPoints = {From, To};
		return true;
	}
	const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(
		GetWorld(), From, To, const_cast<APDRangedEnemyController*>(this), GetDefaultNavigationFilterClass());
	if (!IsValid(Path) || !Path->IsValid() || Path->IsPartial() || Path->PathPoints.Num() < 2) return false;
	OutPoints = Path->PathPoints;
	// 경로 탐색이 시작/끝을 NavMesh로 보정한 거리도 이동 길이에 포함한다.
	OutPoints.Insert(From, 0);
	OutPoints.Add(To);
	return true;
}

bool APDRangedEnemyController::IsRoutePointExposed(const FVector& Feet, const FVector& ThreatEye, const AActor* Threat) const
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!Enemy) return true;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDAICoverRoute), false, Enemy);
	if (Threat) Params.AddIgnoredActor(Threat);
	TArray<AActor*> Attached;
	Enemy->GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	const float Height = Enemy->GetCoverHalfHeight(EPDAICoverPosture::Standing);
	const ECollisionChannel Channel = GetHeldShotChannel(*Enemy);
	return !GetWorld()->LineTraceTestByChannel(ThreatEye, Feet + FVector(0, 0, Height), Channel, Params)
		|| !GetWorld()->LineTraceTestByChannel(ThreatEye, Feet + FVector(0, 0, Height * 1.8f), Channel, Params);
}

bool APDRangedEnemyController::EvaluateCoverRoute(const TArray<FVector>& Points, const FVector& ThreatEye,
	const AActor* Threat, const float MaxLength, const bool bPeek, FPDAICoverRouteEvaluation& OutRoute, FName& OutFailureReason) const
{
	OutRoute = FPDAICoverRouteEvaluation();
	OutFailureReason = NAME_None;
	const auto Reject = [this, &OutFailureReason, &OutRoute, bPeek](const TCHAR* Reason)
	{
		OutFailureReason = FName(Reason);
		if (CVarCoverDebug.GetValueOnGameThread() > 1)
			UE_LOG(LogTemp, Log, TEXT("[CoverRoute] %s mode=%s rejected=%s length=%.1f nearest=%.1f"),
				*GetName(), bPeek ? TEXT("Peek") : TEXT("Entry"), Reason, OutRoute.Length, OutRoute.NearestThreatDistance);
		return false;
	};
	if (Points.IsEmpty() || ThreatEye.ContainsNaN()) return Reject(TEXT("InvalidRoute"));
	for (const FVector& Point : Points)
		if (Point.ContainsNaN()) return Reject(TEXT("InvalidRoute"));
	OutRoute.NearestThreatDistance = static_cast<float>(FVector::Dist(Points[0], ThreatEye));
	for (int32 Index = 1; Index < Points.Num(); ++Index)
	{
		OutRoute.Length += static_cast<float>(FVector::Dist(Points[Index - 1], Points[Index]));
		const FVector Nearest = FMath::ClosestPointOnSegment(ThreatEye, Points[Index - 1], Points[Index]);
		OutRoute.NearestThreatDistance = FMath::Min(OutRoute.NearestThreatDistance,
			static_cast<float>(FVector::Dist(Nearest, ThreatEye)));
	}
	if (!FMath::IsFinite(OutRoute.Length) || OutRoute.Length > FMath::Max(0.0f, MaxLength))
		return Reject(bPeek ? TEXT("PeekRouteTooLong") : TEXT("EntryRouteTooLong"));
	const float DirectDistance = static_cast<float>(FVector::Dist(Points[0], Points.Last()));
	if (bPeek && OutRoute.Length > DirectDistance * FMath::Max(1.0f, MaxPeekDetourRatio) + 1.0f)
		return Reject(TEXT("PeekRouteDetour"));
	const float Clearance = FMath::Max(0.0f, CoverThreatClearanceCm);
	const float StartDistance = static_cast<float>(FVector::Dist(Points[0], ThreatEye));
	const float MinimumAllowed = FMath::Max(0.0f, FMath::Min(Clearance, StartDistance) - FMath::Max(0.0f, CoverApproachToleranceCm));
	if (OutRoute.NearestThreatDistance < MinimumAllowed) return Reject(TEXT("RouteApproachesThreat"));
	if (OutRoute.Length <= UE_SMALL_NUMBER) return true;

	// 경로 전체를 균등하게 나눠 굴곡 개수와 무관하게 샘플 수를 제한한다.
	const int32 Samples = FMath::Clamp(FMath::CeilToInt(OutRoute.Length / FMath::Max(25.0f, CoverRouteSampleSpacingCm)), 1, 32);
	const float Step = OutRoute.Length / Samples;
	int32 Segment = 1;
	float SegmentStart = 0.0f;
	float SegmentLength = static_cast<float>(FVector::Dist(Points[0], Points[1]));
	float ProximityLength = 0.0f;
	for (int32 Index = 0; Index < Samples; ++Index)
	{
		const float Distance = (Index + 0.5f) * Step;
		while (Segment < Points.Num() - 1 && SegmentStart + SegmentLength < Distance)
		{
			SegmentStart += SegmentLength;
			++Segment;
			SegmentLength = static_cast<float>(FVector::Dist(Points[Segment - 1], Points[Segment]));
		}
		const float Alpha = SegmentLength > UE_SMALL_NUMBER ? FMath::Clamp((Distance - SegmentStart) / SegmentLength, 0.0f, 1.0f) : 0.0f;
		const FVector Sample = FMath::Lerp(Points[Segment - 1], Points[Segment], Alpha);
		if (IsRoutePointExposed(Sample, ThreatEye, Threat)) OutRoute.ExposedLength += Step;
		if (Clearance > UE_SMALL_NUMBER)
			ProximityLength += Step * FMath::Clamp(1.0f - static_cast<float>(FVector::Dist(Sample, ThreatEye)) / Clearance, 0.0f, 1.0f);
	}
	OutRoute.Score = OutRoute.Length + OutRoute.ExposedLength * FMath::Max(0.0f, CoverExposureWeight)
		+ ProximityLength * FMath::Max(0.0f, CoverProximityWeight);
	if (CVarCoverDebug.GetValueOnGameThread() > 1)
		UE_LOG(LogTemp, Log, TEXT("[CoverRoute] %s mode=%s length=%.1f exposed=%.1f nearest=%.1f score=%.1f from=%s to=%s"),
			*GetName(), bPeek ? TEXT("Peek") : TEXT("Entry"), OutRoute.Length, OutRoute.ExposedLength,
			OutRoute.NearestThreatDistance, OutRoute.Score, *Points[0].ToCompactString(), *Points.Last().ToCompactString());
	return true;
}

bool APDRangedEnemyController::IsHiddenFromCombatThreat(const FVector& Hide, AActor* Target, const EPDAICoverPosture Posture,
	FName* OutFailure) const
{
	if (!IsValid(Target))
	{
		if (OutFailure) *OutFailure = TEXT("InvalidTarget");
		return false;
	}
	// 후보 평가·확정 기준·유지 재검사가 같은 위협 위치를 쓴다. 보이는 동안 판단(0.25초)마다 표적의 눈 위치로 갱신되는
	// 마지막 관측 위치다. 표적의 현재 위치를 따로 읽지 않으므로 평가는 통과했는데 확정 기준은 실패하는 일이 없다.
	return IsHiddenFromThreat(Hide, TargetSensing->GetLastSeenEyeLocation(), Posture, Target, OutFailure);
}

bool APDRangedEnemyController::IsHiddenFromThreat(const FVector& Hide, const FVector& ThreatEye,
	const EPDAICoverPosture Posture, const AActor* IgnoredThreat, FName* OutFailure,
	TArray<TWeakObjectPtr<UPrimitiveComponent>>* OutBlockers) const
{
	if (OutBlockers) OutBlockers->Reset();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!Enemy)
	{
		if (OutFailure) *OutFailure = TEXT("NoPawn");
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDAICoverHide), false);
	Params.AddIgnoredActor(Enemy);
	if (IgnoredThreat) Params.AddIgnoredActor(IgnoredThreat);
	// 든 무기와 몸에 붙은 장비(넣어 둔 무기 등)는 엄폐물로 세지 않는다.
	if (const UPDHeldItemComponent* HeldItems = Enemy->GetHeldItemComponent())
	{
		if (const APDWorldItemActor* Item = HeldItems->GetHeldItem()) Params.AddIgnoredActor(Item);
	}
	TArray<AActor*> Attached;
	Enemy->GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);

	// 검사점은 아직 도착하지 않은 후보에서도 같게 나오도록 현재 액터 위치·회전·애니메이션을 쓰지 않는다.
	// NavMesh 위치(발밑)에서 자세별 캡슐 높이(스케일 적용)의 비율로 높이를 정하고, 좌우 폭에는 캡슐 스케일만 곱한다.
	// 좌우는 위협을 정면으로 보는 몸 기준이다. 교전 중에는 컨트롤러가 표적에 초점을 두고 몸을 돌리며,
	// 위협에서 보았을 때 가장 넓게 드러나는 방향이라 다른 방향을 볼 때보다 보수적이다.
	const FPDAICoverProbeLayout& Layout = Posture == EPDAICoverPosture::Crouching ? CrouchingCoverProbes : StandingCoverProbes;
	const float FullHeight = Enemy->GetCoverHalfHeight(Posture) * 2.0f;
	const float WidthScale = Enemy->GetCapsuleComponent()->GetShapeScale();
	FVector Toward = (ThreatEye - Hide).GetSafeNormal2D();
	if (Toward.IsNearlyZero()) Toward = FVector::ForwardVector;
	const FVector Right(-Toward.Y, Toward.X, 0.0f);
	const auto At = [&Hide, FullHeight](const float HeightRatio) { return Hide + FVector(0, 0, FullHeight * HeightRatio); };
	struct FProbe { const TCHAR* Name; FVector Location; };
	const FProbe Probes[] = {
		{TEXT("Head"), At(Layout.HeadHeightRatio)},
		{TEXT("Torso"), At(Layout.TorsoHeightRatio)},
		{TEXT("LeftElbow"), At(Layout.ElbowHeightRatio) - Right * Layout.ElbowHalfWidthCm * WidthScale},
		{TEXT("RightElbow"), At(Layout.ElbowHeightRatio) + Right * Layout.ElbowHalfWidthCm * WidthScale},
		{TEXT("LeftKnee"), At(Layout.KneeHeightRatio) - Right * Layout.KneeHalfWidthCm * WidthScale},
		{TEXT("RightKnee"), At(Layout.KneeHeightRatio) + Right * Layout.KneeHalfWidthCm * WidthScale},
	};

	const ECollisionChannel ShotChannel = GetHeldShotChannel(*Enemy);
	const bool bCrouching = Posture == EPDAICoverPosture::Crouching;
	const float MaxWallDistance = Enemy->GetCapsuleComponent()->GetScaledCapsuleRadius() + FMath::Max(0.0f, MaxCrouchCoverWallGapCm);
	// 디버그 3: 첫 노출에서 멈추지 않고 6개를 모두 검사해 그린다.
	const bool bDraw = CVarCoverDebug.GetValueOnGameThread() > 2;
	bool bAllProbesHidden = true;
	for (const FProbe& Probe : Probes)
	{
		FHitResult Hit;
		const TCHAR* Result = nullptr;
		if (bCrouching)
		{
			// 숨는 위치에서 위협 쪽으로 검사해야 먼 장애물 뒤의 빈 공간을 엄폐로 오인하지 않는다.
			// 각 검사점을 가리는 가장 가까운 면이 캡슐 가까이에 있어야 하고, 검사점이 장애물 안에서 시작하면 안 된다.
			if (!GetWorld()->LineTraceSingleByChannel(Hit, Probe.Location, ThreatEye, ShotChannel, Params)) Result = TEXT("Exposed");
			else if (Hit.bStartPenetrating) Result = TEXT("InsideObstacle");
			else if (FVector::DistSquared2D(Probe.Location, Hit.ImpactPoint) > FMath::Square(MaxWallDistance)) Result = TEXT("WallTooFar");
		}
		else if (!GetWorld()->LineTraceSingleByChannel(Hit, ThreatEye, Probe.Location, ShotChannel, Params))
		{
			Result = TEXT("Exposed");
		}
		if (bDraw)
		{
			const FColor Color = !Result ? FColor::Green
				: FCString::Strcmp(Result, TEXT("Exposed")) == 0 ? FColor::Red
				: FCString::Strcmp(Result, TEXT("InsideObstacle")) == 0 ? FColor::Orange : FColor::Yellow;
			DrawDebugSphere(GetWorld(), Probe.Location, 6.0f, 6, Color, false, 0.3f);
			DrawDebugLine(GetWorld(), Probe.Location, Hit.bBlockingHit ? FVector(Hit.ImpactPoint) : ThreatEye, Color, false, 0.3f);
		}
		if (!Result)
		{
			// 이 검사점을 실제로 가린 컴포넌트. 유지 중 엄폐물 소실을 위협 위치와 무관하게 판정하는 기준이다.
			if (OutBlockers && Hit.GetComponent()) OutBlockers->AddUnique(Hit.GetComponent());
			continue;
		}
		if (bAllProbesHidden && OutFailure)
		{
			// 노출은 Exposed<검사점>, 웅크림 조건 실패는 <검사점><사유>로 남긴다.
			*OutFailure = FCString::Strcmp(Result, TEXT("Exposed")) == 0
				? FName(*FString::Printf(TEXT("Exposed%s"), Probe.Name)) : FName(*FString::Printf(TEXT("%s%s"), Probe.Name, Result));
		}
		bAllProbesHidden = false;
		if (!bDraw) break;
	}
	return bAllProbesHidden;
}

bool APDRangedEnemyController::BeginCoverHold(FPDAICoverHoldState& State, const FPDAICoverSelection& Cover,
	const FVector& ThreatEye, const AActor* Threat) const
{
	// 확정 직후 첫 재검사 전에 엄폐물이 사라져도 비교할 기준이 있도록, 유지 검사와 같은 위협 위치로 기준을 저장한다.
	State.Reset();
	TArray<TWeakObjectPtr<UPrimitiveComponent>> Blockers;
	if (!IsHiddenFromThreat(Cover.HideLocation, ThreatEye, Cover.HidePosture, Threat, nullptr, &Blockers)) return false;
	State.HiddenThreatEye = ThreatEye;
	State.Blockers = MoveTemp(Blockers);
	return true;
}

bool APDRangedEnemyController::TryConfirmCover(const FPDAICoverSelection& Cover, const bool bHitCover)
{
	const FVector ThreatEye = bHitCover ? HitThreatEyeLocation : TargetSensing->GetLastSeenEyeLocation();
	const AActor* Threat = bHitCover ? HitThreatActor.Get() : CurrentTarget.Get();
	FPDAICoverHoldState Hold;
	if (!BeginCoverHold(Hold, Cover, ThreatEye, Threat))
	{
		UE_CLOG(CVarCoverDebug.GetValueOnGameThread() > 0, LogTemp, Log, TEXT("[CoverConfirm] %s %s rejected: not hidden at %s"),
			*GetName(), bHitCover ? TEXT("HitCover") : TEXT("CombatCover"), *ThreatEye.ToCompactString());
		return false;
	}
	if (!TryReserveCover(Cover, bHitCover)) return false;
	// 아래 대입은 Cover가 SelectedCover·SelectedHitCover를 가리켜도 같은 값이다.
	if (bHitCover)
	{
		SelectedHitCover = Cover;
		HitCoverHold = MoveTemp(Hold);
		HitCoverSearchStatus = EPDAICoverSearchStatus::Ready;
	}
	else
	{
		SelectedCover = Cover;
		CombatCoverHold = MoveTemp(Hold);
		CoverSearchStatus = EPDAICoverSearchStatus::Ready;
	}
	return true;
}

bool APDRangedEnemyController::IsCoverBlockerLost(const FPDAICoverHoldState& State) const
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!Enemy) return false;
	const ECollisionChannel Channel = GetHeldShotChannel(*Enemy);
	for (const TWeakObjectPtr<UPrimitiveComponent>& Blocker : State.Blockers)
	{
		// 파괴(액터 제거 포함)·충돌 해제(액터 충돌 끄기 포함)·사격 채널 통과로 바뀐 엄폐물은 더 이상 막지 않는다.
		const UPrimitiveComponent* Component = Blocker.Get();
		if (!IsValid(Component) || !IsValid(Component->GetOwner()) || Component->GetOwner()->IsActorBeingDestroyed()
			|| !Component->IsRegistered() || !Component->IsQueryCollisionEnabled()
			|| Component->GetCollisionResponseToChannel(Channel) != ECR_Block) return true;
	}
	return false;
}

bool APDRangedEnemyController::IsHeldCoverStillHidden(const FPDAICoverSelection& Cover, const FVector& ThreatEye,
	const AActor* Threat, FPDAICoverHoldState& State, const TCHAR* Label)
{
	const float Now = GetWorld()->GetTimeSeconds();
	const bool bLog = CVarCoverDebug.GetValueOnGameThread() > 0;
	FName Failure;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> Blockers;
	if (IsHiddenFromThreat(Cover.HideLocation, ThreatEye, Cover.HidePosture, Threat, &Failure, &Blockers))
	{
		UE_CLOG(bLog && State.ExposedSince >= 0.0f, LogTemp, Log, TEXT("[CoverHold] %s %s hidden again after %.2fs"),
			*GetName(), Label, Now - State.ExposedSince);
		State.ExposedSince = -1.0f;
		State.HiddenThreatEye = ThreatEye;
		State.Blockers = MoveTemp(Blockers);
		return true;
	}
	// 가렸던 엄폐물이 사라졌거나 더 이상 막지 않으면, 위협이 함께 움직였더라도 유예하지 않는다.
	if (IsCoverBlockerLost(State))
	{
		UE_CLOG(bLog, LogTemp, Log, TEXT("[CoverHold] %s %s invalidated: %s, covering component removed or no longer blocking"),
			*GetName(), Label, *Failure.ToString());
		return false;
	}
	// 위협 위치가 가려졌던 그대로인데 드러났으면 엄폐물이 사라지거나 바뀐 것이다. 유예하지 않는다.
	if (State.HiddenThreatEye.IsSet() && State.HiddenThreatEye.GetValue().Equals(ThreatEye, 1.0f))
	{
		UE_CLOG(bLog, LogTemp, Log, TEXT("[CoverHold] %s %s invalidated: %s with unchanged threat position (cover lost)"),
			*GetName(), Label, *Failure.ToString());
		return false;
	}
	// 가장자리에서 관측된 위협이 조금 움직인 일시적 노출은 유지한다. 그동안 재탐색·자세·이동·사격 보류를 바꾸지 않는다.
	if (State.ExposedSince < 0.0f)
	{
		State.ExposedSince = Now;
		UE_CLOG(bLog, LogTemp, Log, TEXT("[CoverHold] %s %s exposed (%s), grace %.2fs"), *GetName(), Label,
			*Failure.ToString(), CoverExposureGraceSeconds);
	}
	if (Now - State.ExposedSince < CoverExposureGraceSeconds) return true;
	UE_CLOG(bLog, LogTemp, Log, TEXT("[CoverHold] %s %s invalidated: %s exposed for %.2fs"), *GetName(), Label,
		*Failure.ToString(), Now - State.ExposedSince);
	return false;
}

bool APDRangedEnemyController::HasFireLine(const FVector& Fire, AActor* Target, const bool bActualPosition,
	FName* OutBone) const
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!Enemy || !IsValid(Target)) return false;

	const UPDHeldItemComponent* HeldItems = Enemy->GetHeldItemComponent();
	const APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDAimLineTraceTargeting* Targeting = GetHeldShotTargeting(*Enemy);
	const EPDAimTraceOrigin* Override = Targeting ? Targeting->OriginByAimState.Find(EPDAimState::Shouldered) : nullptr;
	const EPDAimTraceOrigin TraceOrigin = Override ? *Override
		: Targeting ? Targeting->TraceOrigin : EPDAimTraceOrigin::SourceViewPoint;
	const FVector ActorLocation = bActualPosition ? Enemy->GetActorLocation()
		: Fire + FVector(0, 0, Enemy->GetCoverHalfHeight(EPDAICoverPosture::Standing));
	FVector Eye;
	FRotator EyeRotation;
	Enemy->GetActorEyesViewPoint(Eye, EyeRotation);
	if (!bActualPosition)
	{
		const APDRangedEnemy* Defaults = Enemy->GetClass()->GetDefaultObject<APDRangedEnemy>();
		Eye = ActorLocation + FVector(0, 0, Defaults->BaseEyeHeight * Enemy->GetActorScale3D().Z);
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDAICoverFire), true, Enemy);
	Params.AddIgnoredActor(Target);
	if (Item) Params.AddIgnoredActor(Item);
	TArray<AActor*> Attached;
	Enemy->GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	Attached.Reset();
	Target->GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	const ECollisionChannel Channel = GetHeldShotChannel(*Enemy);
	const auto CanReach = [&](const FVector& Point)
	{
		const FRotator Aim = (Point - Eye).Rotation();
		if (GetWorld()->LineTraceTestByChannel(Eye, Point, Channel, Params)) return false;

		FVector Origin = Eye;
		if (TraceOrigin == EPDAimTraceOrigin::SourceActor)
		{
			Origin = ActorLocation;
		}
		else if (TraceOrigin == EPDAimTraceOrigin::ItemSocket)
		{
			if (bActualPosition)
			{
				const UMeshComponent* Mesh = Item ? Item->GetItemMesh() : nullptr;
				if (Mesh && Mesh->DoesSocketExist(Targeting->ItemSocketName))
				{
					Origin = Mesh->GetSocketLocation(Targeting->ItemSocketName);
				}
			}
			else
			{
				const FTransform Standing(FRotator(0, Aim.Yaw, 0), ActorLocation, Enemy->GetActorScale3D());
				Origin = Standing.TransformPosition(CoverStandingMuzzleOffset);
			}
			if (FVector::DotProduct(Point - Origin, Aim.Vector()) <= 0.0f) Origin = Eye;
		}
		if (Targeting) Origin += Aim.RotateVector(Targeting->OriginOffset);
		return Origin.Equals(Eye) || !GetWorld()->LineTraceTestByChannel(Origin, Point, Channel, Params);
	};
	if (bActualPosition && ShotAimTarget.Get() == Target && CanReach(PDAIAim::GetPoint(*Target, ShotAimBone)))
	{
		if (OutBone) *OutBone = ShotAimBone;
		return true;
	}
	return PDAIAim::SelectReachableBone(*Target, CanReach, OutBone);
}

bool APDRangedEnemyController::CanFireFromCurrentPosition(FName* OutBone) const
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!Enemy || !Enemy->HasCoverPosture(EPDAICoverPosture::Standing)
		|| !HasFireLine(FVector::ZeroVector, CurrentTarget, true, OutBone)) return false;
	UPDHeldItemComponent* HeldItems = Enemy->GetHeldItemComponent();
	return !HeldItems || !HeldItems->IsFireObstructed();
}

bool APDRangedEnemyController::IsMovingToFirePosition() const
{
	const UPathFollowingComponent* Path = GetPathFollowingComponent();
	return FirePositionMoveId.IsValid() && Path && Path->GetCurrentRequestId() == FirePositionMoveId;
}

void APDRangedEnemyController::StopFirePositionMove()
{
	if (IsMovingToFirePosition()) StopMovement();
	FirePositionMoveId = FAIRequestID::InvalidRequest;
}

bool APDRangedEnemyController::TryMoveToFirePosition()
{
	if (IsMovingToFirePosition()) return true;
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Enemy || !Nav || !IsValid(CurrentTarget) || !Enemy->HasCoverPosture(EPDAICoverPosture::Standing)
		|| GetMoveStatus() != EPathFollowingStatus::Idle) return false;

	const float Now = GetWorld()->GetTimeSeconds();
	if (Now < NextFirePositionSearchTime) return false;
	NextFirePositionSearchTime = Now + 1.0f;

	const FVector Feet = Enemy->GetActorLocation() - FVector(0, 0, Enemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FVector Away = (Feet - CurrentTarget->GetActorLocation()).GetSafeNormal2D();
	if (Away.IsNearlyZero()) return false;
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Away);
	const FVector Directions[] = {Side, -Side, Away, (Away + Side).GetSafeNormal(), (Away - Side).GetSafeNormal()};
	for (const float Distance : {60.0f, 120.0f, 180.0f})
	{
		for (const FVector& Direction : Directions)
		{
			const FVector Candidate = Feet + Direction * Distance;
			FNavLocation Projected;
			if (!Nav->ProjectPointToNavigation(Candidate, Projected, FVector(35, 35, 60))
				|| FVector::DistSquared2D(Feet, Projected.Location) < FMath::Square(35.0f)
				|| !HasFireLine(Projected.Location, CurrentTarget))
			{
				continue;
			}

			TArray<FVector> Points;
			if (!FindCoverRoute(Feet, Projected.Location, Points)) continue;
			float PathLength = 0.0f;
			for (int32 Index = 1; Index < Points.Num(); ++Index)
			{
				PathLength += FVector::Distance(Points[Index - 1], Points[Index]);
			}
			if (PathLength > MaxPeekPathLengthCm) continue;

			FAIMoveRequest Request(Projected.Location);
			Request.SetNavigationFilter(GetDefaultNavigationFilterClass());
			Request.SetAcceptanceRadius(15.0f);
			Request.SetReachTestIncludesAgentRadius(false);
			Request.SetAllowPartialPath(false);
			const FPathFollowingRequestResult Result = MoveTo(Request);
			if (Result.Code == EPathFollowingRequestResult::RequestSuccessful)
			{
				FirePositionMoveId = Result.MoveId;
				return true;
			}
		}
	}
	return false;
}

bool APDRangedEnemyController::TrySelectCoverPair(const FVector& HideCandidate, AActor* Target,
	FPDAICoverSelection& OutCover, FName& OutFailureReason, float& OutScore) const
{
	OutScore = TNumericLimits<float>::Max();
	OutFailureReason = NAME_None;
	const auto Reject = [&OutFailureReason](const TCHAR* Reason)
	{
		OutFailureReason = FName(Reason);
		return false;
	};
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Enemy || !Nav || !IsValid(Target)) return Reject(TEXT("InvalidContext"));
	if (FVector::DistSquared2D(Enemy->GetActorLocation(), HideCandidate) > FMath::Square(MaxCoverDistanceCm))
		return Reject(TEXT("OutsideSearchRange"));
	FNavLocation HideNav;
	if (!Nav->ProjectPointToNavigation(HideCandidate, HideNav, FVector(60, 60, 100)) ||
		FVector::DistSquared2D(HideCandidate, HideNav.Location) > FMath::Square(80.0f))
		return Reject(TEXT("NavigationProjection"));
	FName StandingProbeFailure;
	const bool bStandingHidden = IsHiddenFromCombatThreat(HideNav.Location, Target, EPDAICoverPosture::Standing, &StandingProbeFailure);
	const FVector Feet = Enemy->GetActorLocation() - FVector(0, 0, Enemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (!bStandingHidden)
	{
		if (!Enemy->GetCharacterMovement()->CanEverCrouch()) return Reject(TEXT("CrouchDisabled"));
		FName CrouchProbeFailure;
		if (!IsHiddenFromCombatThreat(HideNav.Location, Target, EPDAICoverPosture::Crouching, &CrouchProbeFailure))
		{
			UE_CLOG(CVarCoverDebug.GetValueOnGameThread() > 1, LogTemp, Log, TEXT("[CoverProbe] %s %s standing=%s crouching=%s"),
				*GetName(), *HideNav.Location.ToCompactString(), *StandingProbeFailure.ToString(), *CrouchProbeFailure.ToString());
			return Reject(TEXT("CrouchNotHiddenOrWallTooFar"));
		}
		if (!Enemy->CanOccupyCoverPosture(HideNav.Location, EPDAICoverPosture::Crouching))
			return Reject(TEXT("CrouchSpaceBlocked"));
		if (!Enemy->CanOccupyCoverPosture(HideNav.Location, EPDAICoverPosture::Standing))
			return Reject(TEXT("StandingSpaceBlocked"));
		if (!HasFireLine(HideNav.Location, Target)) return Reject(TEXT("StandingFireLineBlocked"));
		OutCover.HideLocation = OutCover.FireLocation = HideNav.Location;
		OutCover.HidePosture = EPDAICoverPosture::Crouching;
		if (!IsCoverAvailable(OutCover)) return Reject(TEXT("CoverReserved"));
		TArray<FVector> Points;
		FPDAICoverRouteEvaluation Route;
		if (!FindCoverRoute(Feet, HideNav.Location, Points)) return Reject(TEXT("HideUnreachable"));
		if (!EvaluateCoverRoute(Points, TargetSensing->GetLastSeenEyeLocation(), Target, MaxCoverDistanceCm, false, Route, OutFailureReason)) return false;
		OutScore = Route.Score;
		return true;
	}
	if (!Enemy->CanOccupyCoverPosture(HideNav.Location, EPDAICoverPosture::Standing))
		return Reject(TEXT("StandingSpaceBlocked"));
	TArray<FVector> EntryPoints;
	FPDAICoverRouteEvaluation Entry;
	if (!FindCoverRoute(Feet, HideNav.Location, EntryPoints)) return Reject(TEXT("HideUnreachable"));
	if (!EvaluateCoverRoute(EntryPoints, TargetSensing->GetLastSeenEyeLocation(), Target, MaxCoverDistanceCm, false, Entry, OutFailureReason)) return false;
	const FVector TowardTarget = (TargetSensing->GetLastSeenEyeLocation() - HideNav.Location).GetSafeNormal2D();
	if (TowardTarget.IsNearlyZero()) return Reject(TEXT("NoThreatDirection"));
	const FVector Side(-TowardTarget.Y, TowardTarget.X, 0);
	bool bFoundPair = false;
	for (const float Sign : {1.0f, -1.0f})
	{
		for (const float Scale : {1.0f, 1.5f})
		{
			FNavLocation FireNav;
			const FVector Trial = HideNav.Location + Side * Sign * FireSideStepCm * Scale;
			if (!Nav->ProjectPointToNavigation(Trial, FireNav, FVector(60, 60, 100)) ||
				FVector::DistSquared2D(Trial, FireNav.Location) > FMath::Square(80.0f) ||
				!Enemy->CanOccupyCoverPosture(FireNav.Location, EPDAICoverPosture::Standing) ||
				!HasFireLine(FireNav.Location, Target)) continue;
			FPDAICoverSelection Pair;
			Pair.HideLocation = HideNav.Location;
			Pair.FireLocation = FireNav.Location;
			Pair.HidePosture = EPDAICoverPosture::Standing;
			if (!IsCoverAvailable(Pair)) continue;
			TArray<FVector> PeekPoints;
			FPDAICoverRouteEvaluation Peek;
			FName PeekFailure;
			if (!FindCoverRoute(HideNav.Location, FireNav.Location, PeekPoints)) continue;
			if (!EvaluateCoverRoute(PeekPoints, TargetSensing->GetLastSeenEyeLocation(), Target, MaxPeekPathLengthCm, true, Peek, PeekFailure))
			{
				if (CVarCoverDebug.GetValueOnGameThread() > 1)
					UE_LOG(LogTemp, Log, TEXT("[CoverPeek] %s rejected=%s length=%.1f"), *GetName(), *PeekFailure.ToString(), Peek.Length);
				continue;
			}
			// 일방통행 링크의 역주행이나 복귀할 때만 생기는 큰 우회도 허용하지 않는다.
			TArray<FVector> ReturnPoints;
			FPDAICoverRouteEvaluation ReturnRoute;
			if (!FindCoverRoute(FireNav.Location, HideNav.Location, ReturnPoints)
				|| !EvaluateCoverRoute(ReturnPoints, TargetSensing->GetLastSeenEyeLocation(), Target, MaxPeekPathLengthCm, true, ReturnRoute, PeekFailure)) continue;
			const float Score = Entry.Score + Peek.Score + ReturnRoute.Score;
			if (Score < OutScore)
			{
				OutCover = Pair;
				OutScore = Score;
				bFoundPair = true;
			}
		}
	}
	return bFoundPair || Reject(TEXT("NoValidSideFirePosition"));
}

bool APDRangedEnemyController::HasSelectedHitCover() const
{
	return bHasHitDirectionToInvestigate && !HasVisibleTarget()
		&& HitCoverSearchStatus == EPDAICoverSearchStatus::Ready && HitReservation.IsSet();
}

bool APDRangedEnemyController::GetHitCoverQueryThreat(const int32 QueryID, FVector& OutLocation) const
{
	if (QueryID == INDEX_NONE || QueryID != HitCoverQueryID || !IsHitCoverSearchPending() ||
		!bHasHitDirectionToInvestigate || HasVisibleTarget()) return false;
	OutLocation = HitThreatEyeLocation;
	return true;
}

void APDRangedEnemyController::ResetHitCoverSearch()
{
	GetWorldTimerManager().ClearTimer(HitCoverQueryTimer);
	// AbortQuery도 완료 콜백을 호출할 수 있으므로 식별자/상태부터 무효화한다.
	const int32 PreviousQueryID = HitCoverQueryID;
	HitCoverQueryID = INDEX_NONE;
	HitCoverSearchStatus = EPDAICoverSearchStatus::Idle;
	SelectedHitCover = FPDAICoverSelection();
	HitReservation.Reset();
	HitCoverHold.Reset();
	if (PreviousQueryID != INDEX_NONE)
	{
		if (UEnvQueryManager* Manager = UEnvQueryManager::GetCurrent(GetWorld())) Manager->AbortQuery(PreviousQueryID);
	}
}

void APDRangedEnemyController::FailHitCoverResponse(const bool bNotify)
{
	if (!HasAuthority() || !bHasHitDirectionToInvestigate || HasVisibleTarget()) return;
	ResetHitCoverSearch();
	HitCoverSearchStatus = EPDAICoverSearchStatus::Failed;
	// 피격 방향은 소비하지 않는다. 기존 돌아보기/경계 상태가 이어서 처리한다.
	if (bNotify) OnDecisionChanged.Broadcast();
}

bool APDRangedEnemyController::TrySelectHitCover(const FVector& Candidate, const EPDAICoverPosture Posture,
	FPDAICoverSelection& OutCover, float& OutScore) const
{
	OutScore = TNumericLimits<float>::Max();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Enemy || !Nav || FVector::DistSquared2D(Enemy->GetActorLocation(), Candidate) > FMath::Square(HitCoverSearchRadiusCm) ||
		(Posture == EPDAICoverPosture::Crouching && !Enemy->GetCharacterMovement()->CanEverCrouch())) return false;
	FNavLocation Hide;
	if (!Nav->ProjectPointToNavigation(Candidate, Hide, FVector(60, 60, 100)) ||
		FVector::DistSquared2D(Candidate, Hide.Location) > FMath::Square(80.0f) ||
		FVector::DistSquared2D(Enemy->GetActorLocation(), Hide.Location) > FMath::Square(HitCoverSearchRadiusCm) ||
		!IsHiddenFromThreat(Hide.Location, HitThreatEyeLocation, Posture, HitThreatActor.Get()) ||
		!Enemy->CanOccupyCoverPosture(Hide.Location, Posture) ||
		(Posture == EPDAICoverPosture::Crouching &&
			!Enemy->CanOccupyCoverPosture(Hide.Location, EPDAICoverPosture::Standing))) return false;
	if (FVector::DistSquared2D(Hide.Location, HitApproachOrigin) > FMath::Square(MaxHitApproachDistanceCm)) return false;
	if (bHitApproaching)
	{
		if (FVector::Dist2D(Hide.Location, HitDirectionLocation) + 150.0f >=
			FVector::Dist2D(Enemy->GetActorLocation(), HitDirectionLocation)) return false;
		for (const FVector& Visited : VisitedHitCover)
			if (FVector::DistSquared2D(Hide.Location, Visited) < FMath::Square(150.0f)) return false;
	}
	// 서서 이동해 들어갈 공간은 필요하다. 방어 목적이므로 재노출 위치·사선은 요구하지 않는다.
	OutCover.HideLocation = OutCover.FireLocation = Hide.Location;
	OutCover.HidePosture = Posture;
	if (!IsCoverAvailable(OutCover)) return false;
	const FVector Feet = Enemy->GetActorLocation() - FVector(0, 0, Enemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	TArray<FVector> Points;
	FPDAICoverRouteEvaluation Route;
	FName Failure;
	if (!FindCoverRoute(Feet, Hide.Location, Points)) return false;
	for (const FVector& Point : Points)
		if (FVector::DistSquared2D(Point, HitApproachOrigin) > FMath::Square(MaxHitApproachDistanceCm)) return false;
	if (!EvaluateCoverRoute(Points, HitThreatEyeLocation, HitThreatActor.Get(), HitCoverSearchRadiusCm, false, Route, Failure))
	{
		if (CVarCoverDebug.GetValueOnGameThread() > 1)
			UE_LOG(LogTemp, Log, TEXT("[HitCoverRoute] %s rejected=%s length=%.1f"), *GetName(), *Failure.ToString(), Route.Length);
		return false;
	}
	OutScore = Route.Score + (bHitApproaching ? FVector::Dist2D(Hide.Location, HitDirectionLocation) : 0.0f);
	return true;
}

void APDRangedEnemyController::ContinueHitApproach()
{
	if (HasSelectedHitCover()) VisitedHitCover.Add(SelectedHitCover.HideLocation);
	ResetHitCoverSearch();
	bHitApproaching = true;
	StartHitCoverSearch();
}

bool APDRangedEnemyController::FindHitApproachGoal(FVector& OutGoal, const bool bEvade) const
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Enemy || !Nav || !bHasHitDirectionToInvestigate) return false;
	const FVector Feet = Enemy->GetNavAgentLocation();
	const FVector Toward = (HitDirectionLocation - Feet).GetSafeNormal2D();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Toward);
	for (const float Sign : {1.0f, -1.0f})
	{
		FNavLocation Goal;
		const FVector ApproachGoal = HitApproachOrigin +
			(HitDirectionLocation - HitApproachOrigin).GetClampedToMaxSize2D(MaxHitApproachDistanceCm);
		const FVector Candidate = bEvade ? Feet + Side * Sign * 250.0f : ApproachGoal;
		if (!Nav->ProjectPointToNavigation(Candidate, Goal, FVector(80, 80, 150))) continue;
		TArray<FVector> Points;
		if (!FindCoverRoute(Feet, Goal.Location, Points)) continue;
		bool bWithinRange = true;
		for (const FVector& Point : Points)
			bWithinRange &= FVector::DistSquared2D(Point, HitApproachOrigin) <= FMath::Square(MaxHitApproachDistanceCm);
		if (!bWithinRange) continue;
		OutGoal = Goal.Location;
		return true;
	}
	return false;
}

void APDRangedEnemyController::StartHitCoverSearch()
{
	HitCoverSearchStatus = EPDAICoverSearchStatus::Failed;
	SelectedHitCover = FPDAICoverSelection();
	HitReservation.Reset();
	HitCoverHold.Reset();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !Enemy || !Enemy->IsAlive() || HasVisibleTarget() || !bHasHitDirectionToInvestigate) return;
	if (const APDAICoverPoint* Manual = Enemy->GetCoverPoint())
	{
		float Score;
		FPDAICoverSelection ManualCover;
		if (TrySelectHitCover(Manual->GetHideLocation(), Manual->GetHidePosture(), ManualCover, Score)
			&& TryConfirmCover(ManualCover, true))
		{
			if (CVarCoverDebug.GetValueOnGameThread() > 0)
				UE_LOG(LogTemp, Log, TEXT("[HitCoverSearch] %s manual score=%.1f"), *GetName(), Score);
			return;
		}
	}
	if (!CoverQuery) return;
	HitCoverSearchStatus = EPDAICoverSearchStatus::Searching;
	ScheduleCoverQuery(true);
}

void APDRangedEnemyController::OnHitCoverQueryFinished(TSharedPtr<FEnvQueryResult> Result)
{
	if (!Result.IsValid() || Result->QueryID != HitCoverQueryID || !IsHitCoverSearchPending() ||
		!bHasHitDirectionToInvestigate || HasVisibleTarget()) return;
	HitCoverQueryID = INDEX_NONE;
	HitCoverSearchStatus = EPDAICoverSearchStatus::Failed;
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!Enemy || !Enemy->IsAlive()) return;
	float BestScore = TNumericLimits<float>::Max();
	FPDAICoverSelection BestCover;
	if (Result->IsSuccessful())
	{
		TArray<FVector> Candidates;
		Result->GetAllAsLocations(Candidates);
		const FVector Origin = Enemy->GetActorLocation();
		Candidates.StableSort([&Origin](const FVector& A, const FVector& B)
		{
			return FVector::DistSquared2D(A, Origin) < FVector::DistSquared2D(B, Origin);
		});
		const int32 Count = MaxCoverCandidates > 0 ? FMath::Min(Candidates.Num(), MaxCoverCandidates) : Candidates.Num();
		for (int32 Index = 0; Index < Count; ++Index)
		{
			// NavMesh 보정 최대 80cm와 수치 오차 1cm를 빼도 점수를 이길 수 없으면 검사를 끝낸다.
			if (FMath::Max(0.0f, static_cast<float>(FVector::Dist2D(Candidates[Index], Origin)) - 81.0f) >= BestScore) break;
			FPDAICoverSelection CandidateCover;
			float Score;
			if ((TrySelectHitCover(Candidates[Index], EPDAICoverPosture::Standing, CandidateCover, Score) ||
				TrySelectHitCover(Candidates[Index], EPDAICoverPosture::Crouching, CandidateCover, Score)) && Score < BestScore)
			{
				BestCover = CandidateCover;
				BestScore = Score;
			}
		}
	}
	// 확정(기준 저장·예약)에 실패하면 위에서 정한 탐색 실패 상태가 그대로 남는다.
	if (BestScore < TNumericLimits<float>::Max()) TryConfirmCover(BestCover, true);
	if (CVarCoverDebug.GetValueOnGameThread() > 0)
	{
		UE_LOG(LogTemp, Log, TEXT("[HitCoverSearch] %s ready=%d threat=%s hide=%s score=%.1f"), *GetName(),
			HasSelectedHitCover(), *HitThreatEyeLocation.ToCompactString(), *SelectedHitCover.HideLocation.ToCompactString(), BestScore);
	}
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::StartCoverSearch(AActor* Target)
{
	ResetCombatCover();
	CoverQueryTarget = Target;
	CoverSearchStatus = EPDAICoverSearchStatus::Failed;
	bCoverRefreshRequested = false;
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !Enemy || !Enemy->IsAlive() || !IsValid(Target)) return;
	if (ActiveCoverCycle.IsSet())
	{
		// 하위 Move To가 이전 위치를 복사해 사용 중이다. 부모 태스크가 종료된 뒤에만 새 위치를 발행한다.
		bCoverRefreshRequested = true;
		StopMovement();
		Enemy->SetCoverHold(true);
		return;
	}
	Enemy->SetCoverFallbackActive(false);
	if (const APDAICoverPoint* Manual = Enemy->GetCoverPoint())
	{
		const EPDAICoverPosture Posture = Manual->GetHidePosture();
		const FVector FireCandidate = Posture == EPDAICoverPosture::Crouching
			? Manual->GetHideLocation() : Manual->GetFireLocation();
		FNavLocation Hide, Fire;
		UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
		if (Nav && Nav->ProjectPointToNavigation(Manual->GetHideLocation(), Hide, FVector(60, 60, 100)) &&
			Nav->ProjectPointToNavigation(FireCandidate, Fire, FVector(60, 60, 100)) &&
			FVector::DistSquared2D(Hide.Location, Manual->GetHideLocation()) <= FMath::Square(80.0f) &&
			FVector::DistSquared2D(Fire.Location, FireCandidate) <= FMath::Square(80.0f) &&
			(Posture != EPDAICoverPosture::Crouching || Enemy->GetCharacterMovement()->CanEverCrouch()) &&
			Enemy->CanOccupyCoverPosture(Hide.Location, Posture) &&
			Enemy->CanOccupyCoverPosture(Fire.Location, EPDAICoverPosture::Standing) &&
			IsHiddenFromCombatThreat(Hide.Location, Target, Posture) && HasFireLine(Fire.Location, Target))
		{
			SelectedCover.HideLocation = Hide.Location;
			SelectedCover.FireLocation = Fire.Location;
			SelectedCover.HidePosture = Posture;
			const FVector Feet = Enemy->GetActorLocation() - FVector(0, 0, Enemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			TArray<FVector> EntryPoints, PeekPoints, ReturnPoints;
			FPDAICoverRouteEvaluation Entry, Peek, ReturnRoute;
			FName Failure;
			if (FindCoverRoute(Feet, Hide.Location, EntryPoints)
				&& EvaluateCoverRoute(EntryPoints, TargetSensing->GetLastSeenEyeLocation(), Target, MaxCoverDistanceCm, false, Entry, Failure)
				&& FindCoverRoute(Hide.Location, Fire.Location, PeekPoints)
				&& EvaluateCoverRoute(PeekPoints, TargetSensing->GetLastSeenEyeLocation(), Target, MaxPeekPathLengthCm, true, Peek, Failure)
				&& FindCoverRoute(Fire.Location, Hide.Location, ReturnPoints)
				&& EvaluateCoverRoute(ReturnPoints, TargetSensing->GetLastSeenEyeLocation(), Target, MaxPeekPathLengthCm, true, ReturnRoute, Failure)
				&& TryConfirmCover(SelectedCover, false))
			{
				if (CVarCoverDebug.GetValueOnGameThread() > 0)
					UE_LOG(LogTemp, Log, TEXT("[CoverSearch] %s manual entry=%.1f peek=%.1f return=%.1f score=%.1f"),
						*GetName(), Entry.Length, Peek.Length, ReturnRoute.Length, Entry.Score + Peek.Score + ReturnRoute.Score);
				return;
			}
		}
	}
	if (!CoverQuery) return;
	CoverSearchStatus = EPDAICoverSearchStatus::Searching;
	ScheduleCoverQuery(false);
}

void APDRangedEnemyController::ScheduleCoverQuery(const bool bHitCover)
{
	const double Now = GetWorld()->GetTimeSeconds();
	const float Delay = static_cast<float>(FMath::Max(0.0, NextCoverQueryTime - Now))
		+ FMath::FRandRange(0.0f, FMath::Max(0.0f, CoverQueryStartJitterSeconds));
	if (Delay <= KINDA_SMALL_NUMBER)
	{
		ExecuteCoverQuery(bHitCover);
		return;
	}
	GetWorldTimerManager().SetTimer(bHitCover ? HitCoverQueryTimer : CombatCoverQueryTimer,
		FTimerDelegate::CreateUObject(this, &ThisClass::ExecuteCoverQuery, bHitCover), Delay, false);
}

void APDRangedEnemyController::ExecuteCoverQuery(const bool bHitCover)
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !Enemy || !Enemy->IsAlive() || !CoverQuery) return;
	if (bHitCover)
	{
		if (!IsHitCoverSearchPending() || !bHasHitDirectionToInvestigate || HasVisibleTarget()) return;
	}
	else if (CoverSearchStatus != EPDAICoverSearchStatus::Searching || !IsValid(CurrentTarget)
		|| CoverQueryTarget.Get() != CurrentTarget.Get()) return;
	// 교전/피격 요청 중 다른 쪽이 먼저 실행됐을 수도 있으므로 실제 실행 시점에도 간격을 확인한다.
	if (GetWorld()->GetTimeSeconds() < NextCoverQueryTime)
	{
		ScheduleCoverQuery(bHitCover);
		return;
	}
	NextCoverQueryTime = GetWorld()->GetTimeSeconds() + FMath::Max(0.0f, CoverQueryMinIntervalSeconds);
	FEnvQueryRequest Request(CoverQuery, this);
	if (bHitCover)
	{
		HitCoverQueryID = Request.Execute(EEnvQueryRunMode::AllMatching, this, &ThisClass::OnHitCoverQueryFinished);
		if (HitCoverQueryID == INDEX_NONE) HitCoverSearchStatus = EPDAICoverSearchStatus::Failed;
	}
	else
	{
		CoverQueryID = Request.Execute(EEnvQueryRunMode::AllMatching, this, &ThisClass::OnCoverQueryFinished);
		if (CoverQueryID == INDEX_NONE) CoverSearchStatus = EPDAICoverSearchStatus::Failed;
	}
}

void APDRangedEnemyController::OnCoverQueryFinished(TSharedPtr<FEnvQueryResult> Result)
{
	if (!Result.IsValid() || Result->QueryID != CoverQueryID || CoverSearchStatus != EPDAICoverSearchStatus::Searching ||
		!IsValid(CurrentTarget) || CurrentTarget.Get() != CoverQueryTarget.Get()) return;
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!Enemy || !Enemy->IsAlive()) return;
	CoverQueryID = INDEX_NONE;
	CoverSearchStatus = EPDAICoverSearchStatus::Failed;
	const double SearchStart = FPlatformTime::Seconds();
	const int32 DebugLevel = CVarCoverDebug.GetValueOnGameThread();
	TMap<FName, int32> RejectionCounts;
	int32 ReturnedCount = 0;
	int32 CheckedCount = 0;
	float BestScore = TNumericLimits<float>::Max();
	FPDAICoverSelection BestCover;
	if (Result->IsSuccessful())
	{
		TArray<FVector> Candidates;
		Result->GetAllAsLocations(Candidates);
		ReturnedCount = Candidates.Num();
		const FVector EnemyLocation = Enemy->GetActorLocation();
		Candidates.StableSort([&EnemyLocation](const FVector& A, const FVector& B)
		{
			return FVector::DistSquared2D(A, EnemyLocation) < FVector::DistSquared2D(B, EnemyLocation);
		});
		const int32 Count = MaxCoverCandidates > 0 ? FMath::Min(Candidates.Num(), MaxCoverCandidates) : Candidates.Num();
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (FMath::Max(0.0f, static_cast<float>(FVector::Dist2D(Candidates[Index], EnemyLocation)) - 81.0f) >= BestScore) break;
			++CheckedCount;
			FName FailureReason;
			FPDAICoverSelection CandidateCover;
			float Score;
			if (TrySelectCoverPair(Candidates[Index], CurrentTarget, CandidateCover, FailureReason, Score))
			{
				if (Score < BestScore)
				{
					BestScore = Score;
					BestCover = CandidateCover;
				}
				if (DebugLevel > 1)
					UE_LOG(LogTemp, Log, TEXT("[CoverSearch] %s accepted=%s score=%.1f"), *GetName(), *Candidates[Index].ToCompactString(), Score);
				continue;
			}
			if (DebugLevel > 0) ++RejectionCounts.FindOrAdd(FailureReason);
			if (DebugLevel > 1)
			{
				UE_LOG(LogTemp, Log, TEXT("[CoverSearch] %s rejected %s: %s"), *GetName(),
					*Candidates[Index].ToCompactString(), *FailureReason.ToString());
			}
		}
	}
	// 확정(기준 저장·예약)에 실패하면 위에서 정한 탐색 실패 상태가 그대로 남는다.
	if (BestScore < TNumericLimits<float>::Max()) TryConfirmCover(BestCover, false);
	if (DebugLevel > 0)
	{
		const bool bReady = CoverSearchStatus == EPDAICoverSearchStatus::Ready;
		UE_LOG(LogTemp, Log, TEXT("[CoverSearch] %s returned=%d checked=%d ready=%d posture=%s hide=%s distance=%.1fcm score=%.1f time=%.2fms"),
			*GetName(), ReturnedCount, CheckedCount, bReady,
			bReady ? (SelectedCover.HidePosture == EPDAICoverPosture::Crouching ? TEXT("Crouching") : TEXT("Standing")) : TEXT("None"),
			*SelectedCover.HideLocation.ToCompactString(), bReady ? FVector::Dist2D(Enemy->GetActorLocation(), SelectedCover.HideLocation) : 0.0f,
			BestScore,
			(FPlatformTime::Seconds() - SearchStart) * 1000.0);
		for (const TPair<FName, int32>& Rejection : RejectionCounts)
		{
			UE_LOG(LogTemp, Log, TEXT("[CoverSearch] %s %s=%d"), *GetName(), *Rejection.Key.ToString(), Rejection.Value);
		}
	}
	OnDecisionChanged.Broadcast();
}

bool APDRangedEnemyController::IsHostile_Implementation(AActor* Candidate) const
{
	const APawn* CandidatePawn = Cast<APawn>(Candidate);
	return CandidatePawn && CandidatePawn->IsPlayerControlled();
}

void APDRangedEnemyController::BeginCombatFocus()
{
	if (bCombatFocusActive || !IsValid(CurrentTarget)) return;
	EndInvestigationScan();
	// 교전으로 넘어가면 수색 이동·속도를 남기지 않는다(수색 상태의 종료보다 먼저 올 수 있다).
	EndSearchSweep();
	ACharacter* EnemyCharacter = Cast<ACharacter>(GetPawn());
	UCharacterMovementComponent* Movement = EnemyCharacter ? EnemyCharacter->GetCharacterMovement() : nullptr;
	if (!Movement) return;

	bPreviousOrientRotationToMovement = Movement->bOrientRotationToMovement;
	bPreviousUseControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
	bCombatFocusActive = true;
	if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(EnemyCharacter))
	{
		// Combat 진입만 새 교전을 시작한다. 표적 교체·수색 후 복귀는 같은 교전을 유지한다.
		Enemy->BeginEngagement();
		Enemy->SetCombatAiming(true);
	}
	Movement->bOrientRotationToMovement = false;
	Movement->bUseControllerDesiredRotation = true;
	SetFocus(CurrentTarget.Get());
	// 직접 발견으로 시작한 교전이면 주변 동료에게 한 번 알린다(재진입·지원 대응은 SendAllyAlert가 거른다).
	SendAllyAlert(*CurrentTarget);
}

void APDRangedEnemyController::SendAllyAlert(AActor& Target)
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive() || !Enemy->IsEngagementActive() || !Enemy->CanSendAllyAlert()) return;
	Enemy->MarkAllyAlertSent();
	// 교전 표적은 시야 안에서만 고르므로, 마지막 관측 위치가 곧 발견 당시 위치다(수색 코드와 같은 액터 위치 기준).
	const FVector SeenLocation = TargetSensing->GetLastSeenLocation();
	const FVector Origin = Enemy->GetActorLocation();
	const float RadiusSquared = FMath::Square(FMath::Max(0.0f, AllyAlertRadiusCm));
	TArray<APDRangedEnemyController*> Receivers;
	for (TActorIterator<APDRangedEnemy> It(GetWorld()); It; ++It)
	{
		APDRangedEnemy* Ally = *It;
		if (Ally == Enemy || !IsValid(Ally) || !Ally->IsAlive() || IsHostile(Ally)) continue;
		if (FVector::DistSquared(Ally->GetActorLocation(), Origin) > RadiusSquared) continue;
		if (APDRangedEnemyController* AllyAI = Cast<APDRangedEnemyController>(Ally->GetController()))
		{
			Receivers.Add(AllyAI);
		}
	}
	// 수신 처리(표적 재선정)가 액터 목록을 바꾸지 않도록 순회를 마친 뒤 전달한다.
	for (APDRangedEnemyController* AllyAI : Receivers)
	{
		if (IsValid(AllyAI)) AllyAI->ReceiveAllyAlert(*Enemy, Target, SeenLocation);
	}
}

bool APDRangedEnemyController::ReceiveAllyAlert(const APawn& Sender, AActor& Target, const FVector& SeenLocation)
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive() || Enemy == &Sender) return false;
	const APDCharacterBase* TargetCharacter = Cast<APDCharacterBase>(&Target);
	const UPDHealthComponent* TargetHealth = TargetCharacter ? TargetCharacter->GetHealthComponent() : nullptr;
	if (!IsValid(&Target) || !IsHostile(&Target) || (TargetHealth && !TargetHealth->IsAlive())) return false;
	// 단서 우선순위: 직접 관측·진행 중 교전 > 피격 대응 > 소리·직접 목격 단서 > 동료 알림.
	// 이미 대응 중이면 추가 알림을 무시해 이동·수색을 다시 시작하지 않는다.
	if (HasVisibleTarget() || Enemy->IsEngagementActive() || Enemy->HasJoinedByAllyAlert() || bHasAllyAlert
		|| bHasHitDirectionToInvestigate || TargetSensing->HasNoise() || TargetSensing->HasLastSeenLocation()) return false;
	// 이번 교전에서 이 적은 다시 알리지 않는다(직접 재발견해도 같은 지원 대응이다).
	Enemy->MarkJoinedByAllyAlert();
	// 지금 직접 보이면 기존 표적 선정 규칙으로 교전한다. 알림은 시야 판정을 바꾸지 않는다.
	SelectVisibleTarget();
	if (HasVisibleTarget()) return true;
	bHasAllyAlert = true;
	AllyAlertLocation = SeenLocation;
	AllyAlertTarget = &Target;
	OnDecisionChanged.Broadcast();
	return true;
}

void APDRangedEnemyController::ResetAllyAlertResponse()
{
	bHasAllyAlert = false;
	AllyAlertLocation = FVector::ZeroVector;
	AllyAlertTarget.Reset();
}

void APDRangedEnemyController::BeginInvestigationScan()
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive() || bCombatFocusActive) return;
	InvestigationScanStartTime = GetWorld()->GetTimeSeconds();
	InvestigationNoiseLocation = GetInvestigateLocation();
	InvestigationScanDirection = -InvestigationScanDirection;
	Enemy->SetInvestigationScan(0.0f, true);
	GetWorldTimerManager().SetTimer(InvestigationScanTimer, this,
		&APDRangedEnemyController::UpdateInvestigationScan, 0.05f, true);
}

void APDRangedEnemyController::EndInvestigationScan()
{
	GetWorldTimerManager().ClearTimer(InvestigationScanTimer);
	if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn()))
	{
		Enemy->SetInvestigationScan(0.0f, false);
	}
}

void APDRangedEnemyController::UpdateInvestigationScan()
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!IsValid(Enemy) || !Enemy->IsAlive() || bCombatFocusActive)
	{
		EndInvestigationScan();
		return;
	}
	const float ElapsedSeconds = GetWorld()->GetTimeSeconds() - InvestigationScanStartTime;
	Enemy->SetInvestigationScan(InvestigationScanDirection * 45.0f * FMath::Sin(ElapsedSeconds), true);
}

void APDRangedEnemyController::BeginSearchSweep(const FVector& Center)
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!IsValid(Enemy) || !Enemy->IsAlive()) return;
	SearchSweep->BeginSearch(Center);
}

void APDRangedEnemyController::UpdateSearchSweep(const float DeltaSeconds)
{
	if (!SearchSweep->IsSearching()) return;
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!IsValid(Enemy) || !Enemy->IsAlive())
	{
		EndSearchSweep();
		return;
	}
	SearchSweep->UpdateSearch(DeltaSeconds);
}

void APDRangedEnemyController::EndSearchSweep()
{
	SearchSweep->EndSearch();
}

void APDRangedEnemyController::EndCombatFocus()
{
	StopFirePositionMove();
	// 엄폐 무효화가 상위 전투 상태까지 종료시켜도, 재관측 중인 표적의 재탐색 요청은 유지한다.
	const APDRangedEnemy* ControlledEnemy = Cast<APDRangedEnemy>(GetPawn());
	bCoverRefreshRequested = bCoverRefreshRequested && IsValid(CurrentTarget) && ControlledEnemy && ControlledEnemy->IsAlive();
	ResetCombatCover();
	if (!bCombatFocusActive) return;
	ClearFocus(EAIFocusPriority::Gameplay);
	if (ACharacter* EnemyCharacter = Cast<ACharacter>(GetPawn()))
	{
		if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(EnemyCharacter))
		{
			Enemy->SetCombatAiming(false);
		}
		if (UCharacterMovementComponent* Movement = EnemyCharacter->GetCharacterMovement())
		{
			Movement->bOrientRotationToMovement = bPreviousOrientRotationToMovement;
			Movement->bUseControllerDesiredRotation = bPreviousUseControllerDesiredRotation;
		}
	}
	bCombatFocusActive = false;
}

void APDRangedEnemyController::SelectVisibleTarget()
{
	const APDRangedEnemy* ControlledEnemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !IsValid(ControlledEnemy) || !ControlledEnemy->IsAlive()) return;
	TArray<AActor*> SeenActors;
	TargetSensing->CollectVisibleTargets(*this, *ControlledEnemy, *Perception, CurrentTarget.Get(),
		[this](AActor* Candidate) { return IsHostile(Candidate); }, SeenActors);

	// 기절한 플레이어는 공격 대상이 아니다. 활동 가능한 표적이 없어도 기절자를 대신 고르지 않는다.
	AActor* NewTarget = TargetSensing->SelectNearestTarget(*ControlledEnemy, SeenActors,
		[this](AActor* Candidate) { return IsHostile(Candidate); }, false);
	const bool bLostSightOfTarget = IsValid(CurrentTarget) && !SeenActors.Contains(CurrentTarget.Get());
	if (NewTarget)
	{
		// 관측으로 교전을 시작하면 피격 전용 탐색 결과/늦은 콜백을 더 이상 사용하지 않는다.
		ResetHitCoverSearch();
		// 시야 안에서 선택한 표적의 위치만 기록한다. 시야 상실 후 위치는 갱신하지 않는다.
		TargetSensing->RememberVisibleTarget(*NewTarget);
		// 직접 관측이 동료 알림 위치보다 우선한다. 지원 대응 여부(재전파 금지)는 교전 끝까지 유지한다.
		ResetAllyAlertResponse();
		bHasHitDirectionToInvestigate = false;
		HitDirectionLocation = FVector::ZeroVector;
	}
	// 엄폐 이동·대기 중 벽에 가려진 것은 표적 상실이 아니다. 마지막 목격 위치는 갱신하지 않고 표적만 유지한다.
	// 사격 위치에서 보류가 풀린 뒤에도 보이지 않으면 그때 표적 상실로 처리한다.
	if (!NewTarget && IsValid(CurrentTarget))
	{
		const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
		const APDCharacterBase* TargetCharacter = Cast<APDCharacterBase>(CurrentTarget.Get());
		const UPDHealthComponent* TargetHealth = TargetCharacter ? TargetCharacter->GetHealthComponent() : nullptr;
		// 기절·사망한 표적은 가려져 있어도 유지하지 않는다.
		if (Enemy && (Enemy->IsCoverHoldActive() || IsMovingToFirePosition()) && !(TargetHealth && !TargetHealth->IsAlive()))
		{
			NewTarget = CurrentTarget;
		}
	}
	if (CurrentTarget != NewTarget)
	{
		StopFirePositionMove();
		NextFirePositionSearchTime = 0.0f;
		if (bLostSightOfTarget && !NewTarget)
		{
			TargetSensing->MarkTargetLost();
		}
		CurrentTarget = NewTarget;
		StartCoverSearch(NewTarget);
		if (bCombatFocusActive)
		{
			if (NewTarget) SetFocus(NewTarget);
			else ClearFocus(EAIFocusPriority::Gameplay);
		}
		if (APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn()))
		{
			if (Enemy->GetAttackTarget())
			{
				if (NewTarget) Enemy->StartAttack(NewTarget);
				else Enemy->StopAttack();
			}
		}
		OnDecisionChanged.Broadcast();
	}
	RefreshSelectedCover();
	if (bCoverRefreshRequested && !ActiveCoverCycle.IsSet() && IsValid(CurrentTarget)
		&& SeenActors.Contains(CurrentTarget.Get()))
	{
		StartCoverSearch(CurrentTarget);
		OnDecisionChanged.Broadcast();
	}
}

void APDRangedEnemyController::OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	if (!HasAuthority() || !GetPawn()) return;
	if (Stimulus.Type == UAISense::GetSenseID<UAISense_Hearing>() && Stimulus.WasSuccessfullySensed() && IsHostile(Actor))
	{
		TargetSensing->RememberNoise(Stimulus.StimulusLocation);
		OnDecisionChanged.Broadcast();
	}
	SelectVisibleTarget();
}

void APDRangedEnemyController::ClearInvestigateNoise()
{
	EndInvestigationScan();
	TargetSensing->ClearNoise();
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::ClearLastSeenInvestigation()
{
	EndInvestigationScan();
	const bool bHadAllyAlert = bHasAllyAlert;
	ResetAllyAlertResponse();
	if (!TargetSensing->HasLastSeenLocation())
	{
		// 동료 알림만 조사했다면 직접 목격 기록(과 그 시점의 소리 기준)은 건드리지 않는다.
		if (bHadAllyAlert) OnDecisionChanged.Broadcast();
		return;
	}
	// 교전 이전에 남은 소리만 함께 소비하고, 시야 상실 뒤 들린 새 소리는 유지한다.
	TargetSensing->ClearLastSeenInvestigation();
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::RecordHitDirection(AActor* Attacker)
{
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetPawn());
	if (!HasAuthority() || !IsValid(Enemy) || !Enemy->IsAlive() || !IsValid(Attacker) ||
		!IsHostile(Attacker) || HasVisibleTarget()) return;
	if (!bHasHitDirectionToInvestigate)
	{
		HitApproachOrigin = Enemy->GetNavAgentLocation();
		VisitedHitCover.Reset();
	}
	ResetHitCoverSearch();
	bHitApproaching = false;
	HitDirectionLocation = Attacker->GetActorLocation();
	if (FVector::DistSquared2D(GetPawn()->GetActorLocation(), HitDirectionLocation) < 1.0f) return;
	FRotator ThreatRotation;
	Attacker->GetActorEyesViewPoint(HitThreatEyeLocation, ThreatRotation);
	HitThreatActor = Attacker;
	bHasHitDirectionToInvestigate = true;
	++HitRevision;
	StartHitCoverSearch();
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::ClearHitDirectionInvestigation()
{
	if (!HasAuthority()) return;
	EndInvestigationScan();
	ResetHitCoverSearch();
	bHasHitDirectionToInvestigate = false;
	bHitApproaching = false;
	VisitedHitCover.Reset();
	HitThreatActor.Reset();
	HitThreatEyeLocation = FVector::ZeroVector;
	HitDirectionLocation = FVector::ZeroVector;
	OnDecisionChanged.Broadcast();
}

void APDRangedEnemyController::OnControlledEnemyDied(AActor* Killer)
{
	ResetHitCoverSearch();
	ResetCombatCover();
	GetWorldTimerManager().ClearTimer(TargetRefreshTimer);
	EndInvestigationScan();
	EndSearchSweep();
	EndCombatFocus();
	CurrentTarget = nullptr;
	TargetSensing->ClearLastSeen();
	bHasHitDirectionToInvestigate = false;
	TargetSensing->ClearNoise();
	ResetAllyAlertResponse();
	StopMovement();
	StateTreeAI->StopLogic(TEXT("Enemy died"));
	ActiveCoverCycle.Reset();
	// 컴포넌트 틱만 꺼서는 공용 지각 시스템의 감지가 중단되지 않는다.
	Perception->UnregisterComponent();
	SetActorTickEnabled(false);
}
