#include "PDRangedCoverComponent.h"
#include "PDRangedEnemyController.h"
#include "AI/PDAIAim.h"
#include "PDRangedEnemy.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "PDAICoverPoint.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Targeting/PDAimLineTraceTargeting.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "EnvironmentQuery/EnvQueryManager.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Navigation/PathFollowingComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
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

	/** 한 경로의 모든 샘플에서 충돌 무시 목록·높이·무기 채널을 재사용한다. 프레임을 넘겨 캐시하지 않는다. */
	struct FRouteTraceContext
	{
		FCollisionQueryParams Params;
		float Height;
		ECollisionChannel Channel;
		FRouteTraceContext(const APDRangedEnemy& Enemy, const AActor* Threat)
			: Params(SCENE_QUERY_STAT(PDAICoverRoute), false, &Enemy),
			  Height(Enemy.GetCoverHalfHeight(EPDAICoverPosture::Standing)), Channel(GetHeldShotChannel(Enemy))
		{
			if (Threat) Params.AddIgnoredActor(Threat);
			TArray<AActor*> Attached;
			Enemy.GetAttachedActors(Attached, true, true);
			Params.AddIgnoredActors(Attached);
		}
		bool IsExposed(const UWorld& World, const FVector& Feet, const FVector& ThreatEye) const
		{
			return !World.LineTraceTestByChannel(ThreatEye, Feet + FVector(0, 0, Height), Channel, Params)
				|| !World.LineTraceTestByChannel(ThreatEye, Feet + FVector(0, 0, Height * 1.8f), Channel, Params);
		}
	};
}

UPDRangedCoverComponent::UPDRangedCoverComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

APDRangedEnemyController& UPDRangedCoverComponent::Controller() const
{
	return *CastChecked<APDRangedEnemyController>(GetOwner());
}

void UPDRangedCoverComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ResetCoverState();
	Super::EndPlay(EndPlayReason);
}

void UPDRangedCoverComponent::EndCombatCover(const bool bKeepRefresh)
{
	StopFirePositionMove();
	bCoverRefreshRequested &= bKeepRefresh;
	ResetCombatCover();
}

void UPDRangedCoverComponent::ResetCoverState()
{
	StopFirePositionMove();
	ResetCombatCover();
	ResetHitCoverSearch();
	NextCoverQueryTime = 0.0;
	ResetFirePositionRetry();
	bCoverRefreshRequested = false;
	ActiveCoverCycle.Reset();
}

bool UPDRangedCoverComponent::HasSelectedCover() const
{
	auto& AI = Controller();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	return Enemy && Enemy->IsAlive() && !Enemy->IsCoverFallbackActive() && CoverSearchStatus == EPDAICoverSearchStatus::Ready
		&& IsValid(AI.CurrentTarget) && CombatReservation.IsSet();
}

float UPDRangedCoverComponent::GetCoverReservationRadius() const
{
	auto& AI = Controller();
	const ACharacter* ControlledCharacter = Cast<ACharacter>(AI.GetPawn());
	return (ControlledCharacter ? ControlledCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius() : 35.0f)
		+ FMath::Max(0.0f, AI.CoverReservationPaddingCm);
}

bool UPDRangedCoverComponent::IsCoverAvailable(const FPDAICoverSelection& Cover) const
{
	auto& AI = Controller();
	// 서버 게임 스레드에서 검사와 예약을 함께 처리한다. 월드별 컨트롤러를 조회하므로 PIE 월드가 섞이지 않는다.
	for (TActorIterator<APDRangedEnemyController> It(GetWorld()); It; ++It)
	{
		const APDRangedEnemyController* Other = *It;
		const APDRangedEnemy* OtherEnemy = Cast<APDRangedEnemy>(Other->GetPawn());
		if (Other == &AI || !OtherEnemy || !OtherEnemy->IsAlive() || Other->IsActorBeingDestroyed()) continue;
		const float DistanceSquared = FMath::Square(GetCoverReservationRadius() + Other->Cover->GetCoverReservationRadius());
		const auto Overlaps = [&Cover, DistanceSquared](const TOptional<FPDAICoverSelection>& Reservation)
		{
			if (!Reservation.IsSet()) return false;
			const FPDAICoverSelection& OtherCover = Reservation.GetValue();
			return FVector::DistSquared(Cover.HideLocation, OtherCover.HideLocation) < DistanceSquared
				|| FVector::DistSquared(Cover.HideLocation, OtherCover.FireLocation) < DistanceSquared
				|| FVector::DistSquared(Cover.FireLocation, OtherCover.HideLocation) < DistanceSquared
				|| FVector::DistSquared(Cover.FireLocation, OtherCover.FireLocation) < DistanceSquared;
		};
		if (Overlaps(Other->Cover->CombatReservation) || Overlaps(Other->Cover->HitReservation)) return false;
	}
	return true;
}

bool UPDRangedCoverComponent::TryReserveCover(const FPDAICoverSelection& Cover, const bool bHitCover)
{
	auto& AI = Controller();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	if (!AI.HasAuthority() || !Enemy || !Enemy->IsAlive() || !IsCoverAvailable(Cover)) return false;
	(bHitCover ? HitReservation : CombatReservation) = Cover;
	return true;
}

void UPDRangedCoverComponent::ResetCombatCover()
{
	CancelEvaluation(false);
	GetWorld()->GetTimerManager().ClearTimer(CombatCoverQueryTimer);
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

uint32 UPDRangedCoverComponent::BeginCoverCycle()
{
	if (HasSelectedCover()) ActiveCoverCycle = CoverRevision;
	return CoverRevision;
}

bool UPDRangedCoverComponent::IsCoverCycleCurrent(const uint32 Revision) const
{
	return ActiveCoverCycle.IsSet() && ActiveCoverCycle.GetValue() == Revision
		&& Revision == CoverRevision && HasSelectedCover();
}

void UPDRangedCoverComponent::FinishCoverCycle(const uint32 Revision)
{
	auto& AI = Controller();
	if (!ActiveCoverCycle.IsSet() || ActiveCoverCycle.GetValue() != Revision) return;
	ActiveCoverCycle.Reset();
	AI.StopMovement();
	if (Revision == CoverRevision)
	{
		ResetCombatCover();
		CoverSearchStatus = EPDAICoverSearchStatus::Failed;
	}
}

void UPDRangedCoverComponent::RefreshSelectedCover()
{
	auto& AI = Controller();
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	if (!AI.HasAuthority() || !Enemy || !Enemy->IsAlive()) return;
	// 표적 무효화·예약 상실은 즉시 해제한다. 위협 사선 노출만 짧게 유예해 가장자리에서 반복 재탐색하지 않는다.
	if (CoverSearchStatus == EPDAICoverSearchStatus::Ready &&
		(!IsValid(AI.CurrentTarget) || !CombatReservation.IsSet() || !IsHeldCoverStillHidden(SelectedCover,
			AI.TargetSensing->GetLastSeenEyeLocation(), AI.CurrentTarget, CombatCoverHold, TEXT("CombatCover"))))
	{
		UE_CLOG(CVarCoverDebug.GetValueOnGameThread() > 0 && (!IsValid(AI.CurrentTarget) || !CombatReservation.IsSet()), LogTemp, Log,
			TEXT("[CoverHold] %s CombatCover invalidated: %s"), *AI.GetName(),
			!IsValid(AI.CurrentTarget) ? TEXT("target invalid") : TEXT("reservation lost"));
		ResetCombatCover();
		CoverSearchStatus = EPDAICoverSearchStatus::Failed;
		bCoverRefreshRequested = IsValid(AI.CurrentTarget);
		AI.StopMovement();
		if (ActiveCoverCycle.IsSet()) Enemy->SetCoverHold(true);
		AI.OnDecisionChanged.Broadcast();
	}
	if (HitCoverSearchStatus == EPDAICoverSearchStatus::Ready &&
		(!HitReservation.IsSet() || !IsHeldCoverStillHidden(SelectedHitCover, AI.HitThreatEyeLocation,
			AI.HitThreatActor.Get(), HitCoverHold, TEXT("HitCover"))))
	{
		UE_CLOG(CVarCoverDebug.GetValueOnGameThread() > 0 && !HitReservation.IsSet(), LogTemp, Log,
			TEXT("[CoverHold] %s HitCover invalidated: reservation lost"), *AI.GetName());
		AI.StopMovement();
		FailHitCoverResponse();
	}
}

bool UPDRangedCoverComponent::FindCoverRoute(const FVector& From, const FVector& To, TArray<FVector>& OutPoints) const
{
	auto& AI = Controller();
	OutPoints.Reset();
	if (From.Equals(To, 1.0f))
	{
		OutPoints = {From, To};
		return true;
	}
	const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(
		GetWorld(), From, To, &AI, AI.GetDefaultNavigationFilterClass());
	if (!IsValid(Path) || !Path->IsValid() || Path->IsPartial() || Path->PathPoints.Num() < 2) return false;
	OutPoints = Path->PathPoints;
	// 경로 탐색이 시작/끝을 NavMesh로 보정한 거리도 이동 길이에 포함한다.
	OutPoints.Insert(From, 0);
	OutPoints.Add(To);
	return true;
}

bool UPDRangedCoverComponent::EvaluateCoverRoute(const TArray<FVector>& Points, const FVector& ThreatEye,
	const AActor* Threat, const float MaxLength, const bool bPeek, FPDAICoverRouteEvaluation& OutRoute, FName& OutFailureReason) const
{
	auto& AI = Controller();
	OutRoute = FPDAICoverRouteEvaluation();
	OutFailureReason = NAME_None;
	const auto Reject = [this, &AI, &OutFailureReason, &OutRoute, bPeek](const TCHAR* Reason)
	{
		OutFailureReason = FName(Reason);
		if (CVarCoverDebug.GetValueOnGameThread() > 1)
			UE_LOG(LogTemp, Log, TEXT("[CoverRoute] %s mode=%s rejected=%s length=%.1f nearest=%.1f"),
				*AI.GetName(), bPeek ? TEXT("Peek") : TEXT("Entry"), Reason, OutRoute.Length, OutRoute.NearestThreatDistance);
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
	if (bPeek && OutRoute.Length > DirectDistance * FMath::Max(1.0f, AI.MaxPeekDetourRatio) + 1.0f)
		return Reject(TEXT("PeekRouteDetour"));
	const float Clearance = FMath::Max(0.0f, AI.CoverThreatClearanceCm);
	const float StartDistance = static_cast<float>(FVector::Dist(Points[0], ThreatEye));
	const float MinimumAllowed = FMath::Max(0.0f, FMath::Min(Clearance, StartDistance) - FMath::Max(0.0f, AI.CoverApproachToleranceCm));
	if (OutRoute.NearestThreatDistance < MinimumAllowed) return Reject(TEXT("RouteApproachesThreat"));
	if (OutRoute.Length <= UE_SMALL_NUMBER) return true;
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	if (!Enemy) return Reject(TEXT("InvalidContext"));
	const FRouteTraceContext TraceContext(*Enemy, Threat);

	// 경로 전체를 균등하게 나눠 굴곡 개수와 무관하게 샘플 수를 제한한다.
	const int32 Samples = FMath::Clamp(FMath::CeilToInt(OutRoute.Length / FMath::Max(25.0f, AI.CoverRouteSampleSpacingCm)), 1, 32);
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
		if (TraceContext.IsExposed(*GetWorld(), Sample, ThreatEye)) OutRoute.ExposedLength += Step;
		if (Clearance > UE_SMALL_NUMBER)
			ProximityLength += Step * FMath::Clamp(1.0f - static_cast<float>(FVector::Dist(Sample, ThreatEye)) / Clearance, 0.0f, 1.0f);
	}
	OutRoute.Score = OutRoute.Length + OutRoute.ExposedLength * FMath::Max(0.0f, AI.CoverExposureWeight)
		+ ProximityLength * FMath::Max(0.0f, AI.CoverProximityWeight);
	if (CVarCoverDebug.GetValueOnGameThread() > 1)
		UE_LOG(LogTemp, Log, TEXT("[CoverRoute] %s mode=%s length=%.1f exposed=%.1f nearest=%.1f score=%.1f from=%s to=%s"),
			*AI.GetName(), bPeek ? TEXT("Peek") : TEXT("Entry"), OutRoute.Length, OutRoute.ExposedLength,
			OutRoute.NearestThreatDistance, OutRoute.Score, *Points[0].ToCompactString(), *Points.Last().ToCompactString());
	return true;
}

bool UPDRangedCoverComponent::IsHiddenFromCombatThreat(const FVector& Hide, AActor* Target, const EPDAICoverPosture Posture,
	FName* OutFailure) const
{
	if (!IsValid(Target))
	{
		if (OutFailure) *OutFailure = TEXT("InvalidTarget");
		return false;
	}
	// 분할 평가는 마지막 관측 위치의 스냅샷을 쓴다. 확정 직전에는 최신 관측 위치로 다시 평가한다.
	return IsHiddenFromThreat(Hide, CombatThreatEye(), Posture, Target, OutFailure);
}

bool UPDRangedCoverComponent::IsHiddenFromThreat(const FVector& Hide, const FVector& ThreatEye,
	const EPDAICoverPosture Posture, const AActor* IgnoredThreat, FName* OutFailure,
	TArray<TWeakObjectPtr<UPrimitiveComponent>>* OutBlockers) const
{
	auto& AI = Controller();
	if (OutBlockers) OutBlockers->Reset();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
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
	const FPDAICoverProbeLayout& Layout = Posture == EPDAICoverPosture::Crouching ? AI.CrouchingCoverProbes : AI.StandingCoverProbes;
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
	const float MaxWallDistance = Enemy->GetCapsuleComponent()->GetScaledCapsuleRadius() + FMath::Max(0.0f, AI.MaxCrouchCoverWallGapCm);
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

bool UPDRangedCoverComponent::BeginCoverHold(FPDAICoverHoldState& State, const FPDAICoverSelection& Cover,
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

bool UPDRangedCoverComponent::TryConfirmCover(const FPDAICoverSelection& Cover, const bool bHitCover)
{
	auto& AI = Controller();
	const FVector ThreatEye = bHitCover ? AI.HitThreatEyeLocation : AI.TargetSensing->GetLastSeenEyeLocation();
	const AActor* Threat = bHitCover ? AI.HitThreatActor.Get() : AI.CurrentTarget.Get();
	FPDAICoverHoldState Hold;
	if (!BeginCoverHold(Hold, Cover, ThreatEye, Threat))
	{
		UE_CLOG(CVarCoverDebug.GetValueOnGameThread() > 0, LogTemp, Log, TEXT("[CoverConfirm] %s %s rejected: not hidden at %s"),
			*AI.GetName(), bHitCover ? TEXT("HitCover") : TEXT("CombatCover"), *ThreatEye.ToCompactString());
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

bool UPDRangedCoverComponent::IsCoverBlockerLost(const FPDAICoverHoldState& State) const
{
	auto& AI = Controller();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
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

bool UPDRangedCoverComponent::IsHeldCoverStillHidden(const FPDAICoverSelection& Cover, const FVector& ThreatEye,
	const AActor* Threat, FPDAICoverHoldState& State, const TCHAR* Label)
{
	auto& AI = Controller();
	const float Now = GetWorld()->GetTimeSeconds();
	const bool bLog = CVarCoverDebug.GetValueOnGameThread() > 0;
	FName Failure;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> Blockers;
	if (IsHiddenFromThreat(Cover.HideLocation, ThreatEye, Cover.HidePosture, Threat, &Failure, &Blockers))
	{
		UE_CLOG(bLog && State.ExposedSince >= 0.0f, LogTemp, Log, TEXT("[CoverHold] %s %s hidden again after %.2fs"),
			*AI.GetName(), Label, Now - State.ExposedSince);
		State.ExposedSince = -1.0f;
		State.HiddenThreatEye = ThreatEye;
		State.Blockers = MoveTemp(Blockers);
		return true;
	}
	// 가렸던 엄폐물이 사라졌거나 더 이상 막지 않으면, 위협이 함께 움직였더라도 유예하지 않는다.
	if (IsCoverBlockerLost(State))
	{
		UE_CLOG(bLog, LogTemp, Log, TEXT("[CoverHold] %s %s invalidated: %s, covering component removed or no longer blocking"),
			*AI.GetName(), Label, *Failure.ToString());
		return false;
	}
	// 위협 위치가 가려졌던 그대로인데 드러났으면 엄폐물이 사라지거나 바뀐 것이다. 유예하지 않는다.
	if (State.HiddenThreatEye.IsSet() && State.HiddenThreatEye.GetValue().Equals(ThreatEye, 1.0f))
	{
		UE_CLOG(bLog, LogTemp, Log, TEXT("[CoverHold] %s %s invalidated: %s with unchanged threat position (cover lost)"),
			*AI.GetName(), Label, *Failure.ToString());
		return false;
	}
	// 가장자리에서 관측된 위협이 조금 움직인 일시적 노출은 유지한다. 그동안 재탐색·자세·이동·사격 보류를 바꾸지 않는다.
	if (State.ExposedSince < 0.0f)
	{
		State.ExposedSince = Now;
		UE_CLOG(bLog, LogTemp, Log, TEXT("[CoverHold] %s %s exposed (%s), grace %.2fs"), *AI.GetName(), Label,
			*Failure.ToString(), AI.CoverExposureGraceSeconds);
	}
	if (Now - State.ExposedSince < AI.CoverExposureGraceSeconds) return true;
	UE_CLOG(bLog, LogTemp, Log, TEXT("[CoverHold] %s %s invalidated: %s exposed for %.2fs"), *AI.GetName(), Label,
		*Failure.ToString(), Now - State.ExposedSince);
	return false;
}

bool UPDRangedCoverComponent::HasFireLine(const FVector& Fire, AActor* Target, const bool bActualPosition,
	FName* OutBone) const
{
	auto& AI = Controller();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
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
				Origin = Standing.TransformPosition(AI.CoverStandingMuzzleOffset);
			}
			if (FVector::DotProduct(Point - Origin, Aim.Vector()) <= 0.0f) Origin = Eye;
		}
		if (Targeting) Origin += Aim.RotateVector(Targeting->OriginOffset);
		return Origin.Equals(Eye) || !GetWorld()->LineTraceTestByChannel(Origin, Point, Channel, Params);
	};
	if (bActualPosition && AI.ShotAimTarget.Get() == Target && CanReach(PDAIAim::GetPoint(*Target, AI.ShotAimBone)))
	{
		if (OutBone) *OutBone = AI.ShotAimBone;
		return true;
	}
	return PDAIAim::SelectReachableBone(*Target, CanReach, OutBone);
}

bool UPDRangedCoverComponent::CanFireFromCurrentPosition(FName* OutBone) const
{
	auto& AI = Controller();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	if (!Enemy || !Enemy->HasCoverPosture(EPDAICoverPosture::Standing)
		|| !HasFireLine(FVector::ZeroVector, AI.CurrentTarget, true, OutBone)) return false;
	UPDHeldItemComponent* HeldItems = Enemy->GetHeldItemComponent();
	return !HeldItems || !HeldItems->IsFireObstructed();
}

bool UPDRangedCoverComponent::IsMovingToFirePosition() const
{
	const UPathFollowingComponent* Path = Controller().GetPathFollowingComponent();
	return FirePositionMoveId.IsValid() && Path && Path->GetCurrentRequestId() == FirePositionMoveId;
}

void UPDRangedCoverComponent::StopFirePositionMove()
{
	auto& AI = Controller();
	if (IsMovingToFirePosition()) AI.StopMovement();
	FirePositionMoveId = FAIRequestID::InvalidRequest;
}

bool UPDRangedCoverComponent::TryMoveToFirePosition()
{
	auto& AI = Controller();
	if (IsMovingToFirePosition()) return true;
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Enemy || !Nav || !IsValid(AI.CurrentTarget) || !Enemy->HasCoverPosture(EPDAICoverPosture::Standing)
		|| AI.GetMoveStatus() != EPathFollowingStatus::Idle) return false;

	const float Now = GetWorld()->GetTimeSeconds();
	if (Now < NextFirePositionSearchTime) return false;
	NextFirePositionSearchTime = Now + 1.0f;

	const FVector Feet = Enemy->GetActorLocation() - FVector(0, 0, Enemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FVector Away = (Feet - AI.CurrentTarget->GetActorLocation()).GetSafeNormal2D();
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
				|| !HasFireLine(Projected.Location, AI.CurrentTarget))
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
			if (PathLength > AI.MaxPeekPathLengthCm) continue;

			FAIMoveRequest Request(Projected.Location);
			Request.SetNavigationFilter(AI.GetDefaultNavigationFilterClass());
			Request.SetAcceptanceRadius(15.0f);
			Request.SetReachTestIncludesAgentRadius(false);
			Request.SetAllowPartialPath(false);
			const FPathFollowingRequestResult Result = AI.MoveTo(Request);
			if (Result.Code == EPathFollowingRequestResult::RequestSuccessful)
			{
				FirePositionMoveId = Result.MoveId;
				return true;
			}
		}
	}
	return false;
}

bool UPDRangedCoverComponent::TrySelectCoverPair(const FVector& HideCandidate, AActor* Target,
	FPDAICoverSelection& OutCover, FName& OutFailureReason, float& OutScore) const
{
	auto& AI = Controller();
	OutScore = TNumericLimits<float>::Max();
	OutFailureReason = NAME_None;
	const auto Reject = [&OutFailureReason](const TCHAR* Reason)
	{
		OutFailureReason = FName(Reason);
		return false;
	};
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Enemy || !Nav || !IsValid(Target)) return Reject(TEXT("InvalidContext"));
	if (FVector::DistSquared2D(Enemy->GetActorLocation(), HideCandidate) > FMath::Square(AI.MaxCoverDistanceCm))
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
				*AI.GetName(), *HideNav.Location.ToCompactString(), *StandingProbeFailure.ToString(), *CrouchProbeFailure.ToString());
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
		if (!EvaluateCoverRoute(Points, CombatThreatEye(), Target, AI.MaxCoverDistanceCm, false, Route, OutFailureReason)) return false;
		OutScore = Route.Score;
		return true;
	}
	if (!Enemy->CanOccupyCoverPosture(HideNav.Location, EPDAICoverPosture::Standing))
		return Reject(TEXT("StandingSpaceBlocked"));
	TArray<FVector> EntryPoints;
	FPDAICoverRouteEvaluation Entry;
	if (!FindCoverRoute(Feet, HideNav.Location, EntryPoints)) return Reject(TEXT("HideUnreachable"));
	if (!EvaluateCoverRoute(EntryPoints, CombatThreatEye(), Target, AI.MaxCoverDistanceCm, false, Entry, OutFailureReason)) return false;
	const FVector TowardTarget = (CombatThreatEye() - HideNav.Location).GetSafeNormal2D();
	if (TowardTarget.IsNearlyZero()) return Reject(TEXT("NoThreatDirection"));
	const FVector Side(-TowardTarget.Y, TowardTarget.X, 0);
	bool bFoundPair = false;
	for (const float Sign : {1.0f, -1.0f})
	{
		for (const float Scale : {1.0f, 1.5f})
		{
			FNavLocation FireNav;
			const FVector Trial = HideNav.Location + Side * Sign * AI.FireSideStepCm * Scale;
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
			if (!EvaluateCoverRoute(PeekPoints, CombatThreatEye(), Target, AI.MaxPeekPathLengthCm, true, Peek, PeekFailure))
			{
				if (CVarCoverDebug.GetValueOnGameThread() > 1)
					UE_LOG(LogTemp, Log, TEXT("[CoverPeek] %s rejected=%s length=%.1f"), *AI.GetName(), *PeekFailure.ToString(), Peek.Length);
				continue;
			}
			// 일방통행 링크의 역주행이나 복귀할 때만 생기는 큰 우회도 허용하지 않는다.
			TArray<FVector> ReturnPoints;
			FPDAICoverRouteEvaluation ReturnRoute;
			if (!FindCoverRoute(FireNav.Location, HideNav.Location, ReturnPoints)
				|| !EvaluateCoverRoute(ReturnPoints, CombatThreatEye(), Target, AI.MaxPeekPathLengthCm, true, ReturnRoute, PeekFailure)) continue;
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

bool UPDRangedCoverComponent::HasSelectedHitCover() const
{
	auto& AI = Controller();
	return AI.bHasHitDirectionToInvestigate && !AI.HasVisibleTarget()
		&& HitCoverSearchStatus == EPDAICoverSearchStatus::Ready && HitReservation.IsSet();
}

bool UPDRangedCoverComponent::GetHitCoverQueryThreat(const int32 QueryID, FVector& OutLocation) const
{
	auto& AI = Controller();
	if (QueryID == INDEX_NONE || QueryID != HitCoverQueryID || !IsHitCoverSearchPending() ||
		!AI.bHasHitDirectionToInvestigate || AI.HasVisibleTarget()) return false;
	OutLocation = AI.HitThreatEyeLocation;
	return true;
}

void UPDRangedCoverComponent::ResetHitCoverSearch()
{
	CancelEvaluation(true);
	GetWorld()->GetTimerManager().ClearTimer(HitCoverQueryTimer);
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

void UPDRangedCoverComponent::FailHitCoverResponse(const bool bNotify)
{
	auto& AI = Controller();
	if (!AI.HasAuthority() || !AI.bHasHitDirectionToInvestigate || AI.HasVisibleTarget()) return;
	ResetHitCoverSearch();
	HitCoverSearchStatus = EPDAICoverSearchStatus::Failed;
	// 피격 방향은 소비하지 않는다. 기존 돌아보기/경계 상태가 이어서 처리한다.
	if (bNotify) AI.OnDecisionChanged.Broadcast();
}

bool UPDRangedCoverComponent::TrySelectHitCover(const FVector& Candidate, const EPDAICoverPosture Posture,
	FPDAICoverSelection& OutCover, float& OutScore) const
{
	auto& AI = Controller();
	OutScore = TNumericLimits<float>::Max();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Enemy || !Nav || FVector::DistSquared2D(Enemy->GetActorLocation(), Candidate) > FMath::Square(AI.HitCoverSearchRadiusCm) ||
		(Posture == EPDAICoverPosture::Crouching && !Enemy->GetCharacterMovement()->CanEverCrouch())) return false;
	FNavLocation Hide;
	if (!Nav->ProjectPointToNavigation(Candidate, Hide, FVector(60, 60, 100)) ||
		FVector::DistSquared2D(Candidate, Hide.Location) > FMath::Square(80.0f) ||
		FVector::DistSquared2D(Enemy->GetActorLocation(), Hide.Location) > FMath::Square(AI.HitCoverSearchRadiusCm) ||
		!IsHiddenFromThreat(Hide.Location, AI.HitThreatEyeLocation, Posture, AI.HitThreatActor.Get()) ||
		!Enemy->CanOccupyCoverPosture(Hide.Location, Posture) ||
		(Posture == EPDAICoverPosture::Crouching &&
			!Enemy->CanOccupyCoverPosture(Hide.Location, EPDAICoverPosture::Standing))) return false;
	if (FVector::DistSquared2D(Hide.Location, AI.HitApproachOrigin) > FMath::Square(AI.MaxHitApproachDistanceCm)) return false;
	if (AI.bHitApproaching)
	{
		if (FVector::Dist2D(Hide.Location, AI.HitDirectionLocation) + 150.0f >=
			FVector::Dist2D(Enemy->GetActorLocation(), AI.HitDirectionLocation)) return false;
		for (const FVector& Visited : AI.VisitedHitCover)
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
		if (FVector::DistSquared2D(Point, AI.HitApproachOrigin) > FMath::Square(AI.MaxHitApproachDistanceCm)) return false;
	if (!EvaluateCoverRoute(Points, AI.HitThreatEyeLocation, AI.HitThreatActor.Get(), AI.HitCoverSearchRadiusCm, false, Route, Failure))
	{
		if (CVarCoverDebug.GetValueOnGameThread() > 1)
			UE_LOG(LogTemp, Log, TEXT("[HitCoverRoute] %s rejected=%s length=%.1f"), *AI.GetName(), *Failure.ToString(), Route.Length);
		return false;
	}
	OutScore = Route.Score + (AI.bHitApproaching ? FVector::Dist2D(Hide.Location, AI.HitDirectionLocation) : 0.0f);
	return true;
}

bool UPDRangedCoverComponent::FindHitApproachGoal(FVector& OutGoal, const bool bEvade) const
{
	auto& AI = Controller();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Enemy || !Nav || !AI.bHasHitDirectionToInvestigate) return false;
	const FVector Feet = Enemy->GetNavAgentLocation();
	const FVector Toward = (AI.HitDirectionLocation - Feet).GetSafeNormal2D();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Toward);
	for (const float Sign : {1.0f, -1.0f})
	{
		FNavLocation Goal;
		const FVector ApproachGoal = AI.HitApproachOrigin +
			(AI.HitDirectionLocation - AI.HitApproachOrigin).GetClampedToMaxSize2D(AI.MaxHitApproachDistanceCm);
		const FVector Candidate = bEvade ? Feet + Side * Sign * 250.0f : ApproachGoal;
		if (!Nav->ProjectPointToNavigation(Candidate, Goal, FVector(80, 80, 150))) continue;
		TArray<FVector> Points;
		if (!FindCoverRoute(Feet, Goal.Location, Points)) continue;
		bool bWithinRange = true;
		for (const FVector& Point : Points)
			bWithinRange &= FVector::DistSquared2D(Point, AI.HitApproachOrigin) <= FMath::Square(AI.MaxHitApproachDistanceCm);
		if (!bWithinRange) continue;
		OutGoal = Goal.Location;
		return true;
	}
	return false;
}

void UPDRangedCoverComponent::StartHitCoverSearch()
{
	auto& AI = Controller();
	HitCoverSearchStatus = EPDAICoverSearchStatus::Failed;
	SelectedHitCover = FPDAICoverSelection();
	HitReservation.Reset();
	HitCoverHold.Reset();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	if (!AI.HasAuthority() || !Enemy || !Enemy->IsAlive() || AI.HasVisibleTarget() || !AI.bHasHitDirectionToInvestigate) return;
	if (const APDAICoverPoint* Manual = Enemy->GetCoverPoint())
	{
		float Score;
		FPDAICoverSelection ManualCover;
		if (TrySelectHitCover(Manual->GetHideLocation(), Manual->GetHidePosture(), ManualCover, Score)
			&& TryConfirmCover(ManualCover, true))
		{
			if (CVarCoverDebug.GetValueOnGameThread() > 0)
				UE_LOG(LogTemp, Log, TEXT("[HitCoverSearch] %s manual score=%.1f"), *AI.GetName(), Score);
			return;
		}
	}
	if (!AI.CoverQuery) return;
	HitCoverSearchStatus = EPDAICoverSearchStatus::Searching;
	ScheduleCoverQuery(true);
}

void UPDRangedCoverComponent::OnHitCoverQueryFinished(TSharedPtr<FEnvQueryResult> Result)
{
	auto& AI = Controller();
	if (!Result.IsValid() || Result->QueryID != HitCoverQueryID || HitCoverSearchStatus != EPDAICoverSearchStatus::Searching
		|| !AI.bHasHitDirectionToInvestigate || AI.HasVisibleTarget()) return;
	HitCoverQueryID = INDEX_NONE;
	BeginEvaluation(Result, true);
}

void UPDRangedCoverComponent::StartCoverSearch(AActor* Target)
{
	auto& AI = Controller();
	ResetCombatCover();
	CoverQueryTarget = Target;
	CoverSearchStatus = EPDAICoverSearchStatus::Failed;
	bCoverRefreshRequested = false;
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	if (!AI.HasAuthority() || !Enemy || !Enemy->IsAlive() || !IsValid(Target)) return;
	if (ActiveCoverCycle.IsSet())
	{
		// 하위 Move To가 이전 위치를 복사해 사용 중이다. 부모 태스크가 종료된 뒤에만 새 위치를 발행한다.
		bCoverRefreshRequested = true;
		AI.StopMovement();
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
				&& EvaluateCoverRoute(EntryPoints, AI.TargetSensing->GetLastSeenEyeLocation(), Target, AI.MaxCoverDistanceCm, false, Entry, Failure)
				&& FindCoverRoute(Hide.Location, Fire.Location, PeekPoints)
				&& EvaluateCoverRoute(PeekPoints, AI.TargetSensing->GetLastSeenEyeLocation(), Target, AI.MaxPeekPathLengthCm, true, Peek, Failure)
				&& FindCoverRoute(Fire.Location, Hide.Location, ReturnPoints)
				&& EvaluateCoverRoute(ReturnPoints, AI.TargetSensing->GetLastSeenEyeLocation(), Target, AI.MaxPeekPathLengthCm, true, ReturnRoute, Failure)
				&& TryConfirmCover(SelectedCover, false))
			{
				if (CVarCoverDebug.GetValueOnGameThread() > 0)
					UE_LOG(LogTemp, Log, TEXT("[CoverSearch] %s manual entry=%.1f peek=%.1f return=%.1f score=%.1f"),
						*AI.GetName(), Entry.Length, Peek.Length, ReturnRoute.Length, Entry.Score + Peek.Score + ReturnRoute.Score);
				return;
			}
		}
	}
	if (!AI.CoverQuery) return;
	CoverSearchStatus = EPDAICoverSearchStatus::Searching;
	ScheduleCoverQuery(false);
}

void UPDRangedCoverComponent::ScheduleCoverQuery(const bool bHitCover)
{
	auto& AI = Controller();
	const double Now = GetWorld()->GetTimeSeconds();
	const float Delay = static_cast<float>(FMath::Max(0.0, NextCoverQueryTime - Now))
		+ FMath::FRandRange(0.0f, FMath::Max(0.0f, AI.CoverQueryStartJitterSeconds));
	if (Delay <= KINDA_SMALL_NUMBER)
	{
		ExecuteCoverQuery(bHitCover);
		return;
	}
	GetWorld()->GetTimerManager().SetTimer(bHitCover ? HitCoverQueryTimer : CombatCoverQueryTimer,
		FTimerDelegate::CreateUObject(this, &ThisClass::ExecuteCoverQuery, bHitCover), Delay, false);
}

void UPDRangedCoverComponent::ExecuteCoverQuery(const bool bHitCover)
{
	auto& AI = Controller();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	if (!AI.HasAuthority() || !Enemy || !Enemy->IsAlive() || !AI.CoverQuery) return;
	if (bHitCover)
	{
		if (!IsHitCoverSearchPending() || !AI.bHasHitDirectionToInvestigate || AI.HasVisibleTarget()) return;
	}
	else if (CoverSearchStatus != EPDAICoverSearchStatus::Searching || !IsValid(AI.CurrentTarget)
		|| CoverQueryTarget.Get() != AI.CurrentTarget.Get()) return;
	// 교전/피격 요청 중 다른 쪽이 먼저 실행됐을 수도 있으므로 실제 실행 시점에도 간격을 확인한다.
	if (GetWorld()->GetTimeSeconds() < NextCoverQueryTime)
	{
		ScheduleCoverQuery(bHitCover);
		return;
	}
	NextCoverQueryTime = GetWorld()->GetTimeSeconds() + FMath::Max(0.0f, AI.CoverQueryMinIntervalSeconds);
	FEnvQueryRequest Request(AI.CoverQuery, &AI);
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

void UPDRangedCoverComponent::OnCoverQueryFinished(TSharedPtr<FEnvQueryResult> Result)
{
	auto& AI = Controller();
	if (!Result.IsValid() || Result->QueryID != CoverQueryID || CoverSearchStatus != EPDAICoverSearchStatus::Searching
		|| !IsValid(AI.CurrentTarget) || AI.CurrentTarget.Get() != CoverQueryTarget.Get()) return;
	CoverQueryID = INDEX_NONE;
	BeginEvaluation(Result, false);
}


FVector UPDRangedCoverComponent::CombatThreatEye() const
{
	return CombatEvaluation.IsSet() ? CombatEvaluation->ThreatEye : Controller().TargetSensing->GetLastSeenEyeLocation();
}

void UPDRangedCoverComponent::CancelEvaluation(const bool bHitCover)
{
	GetWorld()->GetTimerManager().ClearTimer(bHitCover ? HitEvaluationTimer : CombatEvaluationTimer);
	(bHitCover ? HitEvaluation : CombatEvaluation).Reset();
	++(bHitCover ? HitEvaluationGeneration : CombatEvaluationGeneration);
}

void UPDRangedCoverComponent::BeginEvaluation(TSharedPtr<FEnvQueryResult> Result, const bool bHitCover)
{
	CancelEvaluation(bHitCover);
	auto& AI = Controller();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	if (!Enemy || !Enemy->IsAlive()) return;
	FPDRangedCoverEvaluation Work;
	Work.Pawn = AI.GetPawn();
	Work.Target = bHitCover ? AI.HitThreatActor.Get() : AI.CurrentTarget.Get();
	Work.Origin = Enemy->GetActorLocation();
	Work.ThreatEye = bHitCover ? AI.HitThreatEyeLocation : AI.TargetSensing->GetLastSeenEyeLocation();
	Work.HitRevision = AI.HitRevision;
	if (Result->IsSuccessful()) Result->GetAllAsLocations(Work.Candidates);
	Work.ReturnedCount = Work.Candidates.Num();
	Work.Candidates.StableSort([Origin = Work.Origin](const FVector& A, const FVector& B)
	{
		return FVector::DistSquared2D(A, Origin) < FVector::DistSquared2D(B, Origin);
	});
	if (AI.MaxCoverCandidates > 0 && Work.Candidates.Num() > AI.MaxCoverCandidates)
		Work.Candidates.SetNum(AI.MaxCoverCandidates);
	(bHitCover ? HitEvaluation : CombatEvaluation) = MoveTemp(Work);
	// EQS 완료 콜백에서는 경로 평가를 하지 않는다. 컴포넌트 Tick 없이 필요한 동안만 예약한다.
	const uint32 Generation = bHitCover ? HitEvaluationGeneration : CombatEvaluationGeneration;
	(bHitCover ? HitEvaluationTimer : CombatEvaluationTimer) = GetWorld()->GetTimerManager().SetTimerForNextTick(
		FTimerDelegate::CreateUObject(this, &ThisClass::ProcessEvaluation, bHitCover, Generation));
}

void UPDRangedCoverComponent::ProcessEvaluation(const bool bHitCover, const uint32 Generation)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PDRangedCover_EvaluateBatch);
	const uint32 CurrentGeneration = bHitCover ? HitEvaluationGeneration : CombatEvaluationGeneration;
	auto& Pending = bHitCover ? HitEvaluation : CombatEvaluation;
	if (Generation != CurrentGeneration || !Pending.IsSet()) return;
	auto& AI = Controller();
	const APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(AI.GetPawn());
	const bool bValid = AI.HasAuthority() && Enemy && Enemy->IsAlive() && Pending->Pawn.Get() == Enemy
		&& (bHitCover
			? HitCoverSearchStatus == EPDAICoverSearchStatus::Searching && AI.bHasHitDirectionToInvestigate
				&& !AI.HasVisibleTarget() && Pending->HitRevision == AI.HitRevision
			: CoverSearchStatus == EPDAICoverSearchStatus::Searching && IsValid(AI.CurrentTarget)
				&& Pending->Target.Get() == AI.CurrentTarget.Get());
	if (!bValid)
	{
		CancelEvaluation(bHitCover);
		(bHitCover ? HitCoverSearchStatus : CoverSearchStatus) = EPDAICoverSearchStatus::Failed;
		AI.OnDecisionChanged.Broadcast();
		return;
	}
	FPDRangedCoverEvaluation& Work = Pending.GetValue();
	Work.bOriginMoved |= !Enemy->GetActorLocation().Equals(Work.Origin, 0.01f);
	const double Start = FPlatformTime::Seconds();
	const double Budget = FMath::Max(0.1f, EvaluationBudgetMilliseconds) * 0.001;
	int32 Evaluated = 0;
	while (Work.NextCandidate < Work.Candidates.Num() && Evaluated < FMath::Clamp(CandidatesPerFrame, 1, 32))
	{
		if (Evaluated > 0 && FPlatformTime::Seconds() - Start >= Budget) break;
		const FVector Candidate = Work.Candidates[Work.NextCandidate++];
		if (!Work.bOriginMoved && FMath::Max(0.0f,
			static_cast<float>(FVector::Dist2D(Candidate, Work.Origin)) - 81.0f) >= Work.BestScore)
		{
			Work.NextCandidate = Work.Candidates.Num();
			break;
		}
		++Evaluated;
		++Work.CheckedCount;
		FPDAICoverSelection Selection;
		float Score = TNumericLimits<float>::Max();
		FName Failure;
		const bool bAccepted = bHitCover
			? TrySelectHitCover(Candidate, EPDAICoverPosture::Standing, Selection, Score)
				|| TrySelectHitCover(Candidate, EPDAICoverPosture::Crouching, Selection, Score)
			: TrySelectCoverPair(Candidate, Work.Target.Get(), Selection, Failure, Score);
		if (bHitCover && !bAccepted) Failure = TEXT("HitCoverRejected");
		if (bAccepted && Score < Work.BestScore)
		{
			Work.BestScore = Score;
			Work.BestCover = Selection;
		}
		if (!bAccepted && CVarCoverDebug.GetValueOnGameThread() > 0) ++Work.Rejections.FindOrAdd(Failure);
		if (CVarCoverDebug.GetValueOnGameThread() > 1)
			UE_LOG(LogTemp, Log, TEXT("[CoverSearch] %s hit=%d candidate=%s accepted=%d reason=%s"),
				*AI.GetName(), bHitCover, *Candidate.ToCompactString(), bAccepted, *Failure.ToString());
	}
	Work.CpuSeconds += FPlatformTime::Seconds() - Start;
	if (Work.NextCandidate < Work.Candidates.Num())
	{
		(bHitCover ? HitEvaluationTimer : CombatEvaluationTimer) = GetWorld()->GetTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateUObject(this, &ThisClass::ProcessEvaluation, bHitCover, Generation));
		return;
	}
	if (Evaluated > 0 && Work.BestScore < TNumericLimits<float>::Max())
	{
		// 최종 재검증도 후보 하나 분량의 경로 계산이다. 마지막 후보 프레임의 예산에 더하지 않는다.
		(bHitCover ? HitEvaluationTimer : CombatEvaluationTimer) = GetWorld()->GetTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateUObject(this, &ThisClass::ProcessEvaluation, bHitCover, Generation));
		return;
	}
	// 이전 프레임에 고른 최적 후보도 현재 위치·관측 위협·예약 상태로 다시 검사한다.
	FPDRangedCoverEvaluation Finished = MoveTemp(Work);
	Pending.Reset();
	(bHitCover ? HitCoverSearchStatus : CoverSearchStatus) = EPDAICoverSearchStatus::Failed;
	if (Finished.BestScore < TNumericLimits<float>::Max())
	{
		const double ConfirmStart = FPlatformTime::Seconds();
		FPDAICoverSelection Current;
		float Score;
		FName Failure;
		const bool bStillValid = bHitCover
			? TrySelectHitCover(Finished.BestCover.HideLocation, Finished.BestCover.HidePosture, Current, Score)
			: TrySelectCoverPair(Finished.BestCover.HideLocation, AI.CurrentTarget, Current, Failure, Score);
		if (bStillValid) TryConfirmCover(Current, bHitCover);
		Finished.CpuSeconds += FPlatformTime::Seconds() - ConfirmStart;
	}
	if (CVarCoverDebug.GetValueOnGameThread() > 0)
	{
		UE_LOG(LogTemp, Log, TEXT("[CoverSearch] %s hit=%d returned=%d checked=%d ready=%d cpu=%.2fms"),
			*AI.GetName(), bHitCover, Finished.ReturnedCount, Finished.CheckedCount,
			(bHitCover ? HitCoverSearchStatus : CoverSearchStatus) == EPDAICoverSearchStatus::Ready,
			Finished.CpuSeconds * 1000.0);
		for (const auto& Rejection : Finished.Rejections)
			UE_LOG(LogTemp, Log, TEXT("[CoverSearch] %s rejected=%s count=%d"),
				*AI.GetName(), *Rejection.Key.ToString(), Rejection.Value);
	}
	AI.OnDecisionChanged.Broadcast();
}
