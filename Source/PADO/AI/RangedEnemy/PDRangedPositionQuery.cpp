#include "PDRangedPositionQuery.h"

#include "PDRangedEnemyController.h"
#include "PADO/AI/Components/PDAIThreatMemoryComponent.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	/** 총알 판정 채널(프로젝트 설정의 Weapon). 사격 사선 검사와 같다. */
	constexpr ECollisionChannel WeaponChannel = ECC_GameTraceChannel1;
	/** 가는 길이 드러나는지 재는 간격. */
	constexpr float ExposureStep = 150.0f;
	/** 엄폐·노출을 재는 질의는 쓸 만한 후보를 이만큼 찾으면 더 보지 않는다(선 검사 수를 묶는다). */
	constexpr int32 MaxQualified = 4;
	/** 옆으로 내밀 때 나가 보는 거리. */
	constexpr float PeekOffsets[] = {70.0f, 120.0f};

	struct FCandidate
	{
		FVector Location;
		float Score = 0.0f;
	};

	FCollisionQueryParams MakeParams(const APawn* Pawn, const AActor* Threat)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDRangedPositionQuery), true, Pawn);
		if (Threat) Params.AddIgnoredActor(Threat);
		if (Pawn)
		{
			TArray<AActor*> Attached;
			Pawn->GetAttachedActors(Attached, true, true);
			Params.AddIgnoredActors(Attached);
		}
		return Params;
	}

	/** Start에서 End까지 Channel로 막혔는가. 위협이 든 물건(총 등)에 맞은 것은 막힌 것으로 치지 않는다. */
	bool IsBlocked(const UWorld& World, const FVector& Start, const FVector& End, const ECollisionChannel Channel,
		const FCollisionQueryParams& Params, const AActor* Threat)
	{
		FHitResult Hit;
		if (!World.LineTraceSingleByChannel(Hit, Start, End, Channel, Params)) return false;
		const AActor* HitActor = Hit.GetActor();
		return !(Threat && HitActor && (HitActor->IsOwnedBy(Threat) || HitActor->GetAttachParentActor() == Threat));
	}

	bool Visible(const UWorld& World, const FVector& Eye, const FVector& ThreatEye, const FCollisionQueryParams& Params, const AActor* Threat)
	{
		return !IsBlocked(World, Eye, ThreatEye, ECC_Visibility, Params, Threat);
	}

	bool Shootable(const UWorld& World, const FVector& Eye, const FVector& ThreatEye, const FCollisionQueryParams& Params, const AActor* Threat)
	{
		return Visible(World, Eye, ThreatEye, Params, Threat) && !IsBlocked(World, Eye, ThreatEye, WeaponChannel, Params, Threat);
	}

	bool Covered(const UWorld& World, const FVector& Eye, const FVector& ThreatEye, const FCollisionQueryParams& Params, const AActor* Threat)
	{
		return !Visible(World, Eye, ThreatEye, Params, Threat) && IsBlocked(World, Eye, ThreatEye, WeaponChannel, Params, Threat);
	}

	/** Eye에서 Point로 쏜 총알이 Point에 닿거나, 맞는 곳이 Point에서 HitRadius 안이다(그 앞 엄폐물). */
	bool HitsNearPoint(const UWorld& World, const FVector& Eye, const FVector& Point, const float HitRadius, const FCollisionQueryParams& Params)
	{
		FHitResult Hit;
		if (!World.LineTraceSingleByChannel(Hit, Eye, Point, WeaponChannel, Params)) return true;
		return FVector::DistSquared(Hit.ImpactPoint, Point) <= FMath::Square(HitRadius);
	}

	/** 눈 높이와 가슴 높이(눈의 0.6)가 둘 다 가려진다. */
	bool BodyCovered(const UWorld& World, const FVector& Feet, const float EyeHeight, const FVector& ThreatEye,
		const FCollisionQueryParams& Params, const AActor* Threat)
	{
		return Covered(World, Feet + FVector(0.0f, 0.0f, EyeHeight), ThreatEye, Params, Threat)
			&& Covered(World, Feet + FVector(0.0f, 0.0f, EyeHeight * 0.6f), ThreatEye, Params, Threat);
	}

	/**
	 * Spread가 0보다 크면 ThreatEye 좌우(Feet에서 본 수평 방향)로 Spread만큼 비킨 두 점에서도 몸이 가려져야 한다.
	 * 위치를 정확히 모르는 위협에 대해, 한 점에서만 가려지는 자리(얇은 벽과 일직선인 자리 등)를 엄폐로 믿지 않는다.
	 */
	bool BodyCoveredFromSpread(const UWorld& World, const FVector& Feet, const float EyeHeight, const FVector& ThreatEye, const float Spread,
		const FCollisionQueryParams& Params, const AActor* Threat)
	{
		if (!BodyCovered(World, Feet, EyeHeight, ThreatEye, Params, Threat)) return false;
		if (Spread <= 1.0f) return true;
		const FVector Side = FVector::CrossProduct(FVector::UpVector, (ThreatEye - Feet).GetSafeNormal2D()) * Spread;
		return BodyCovered(World, Feet, EyeHeight, ThreatEye + Side, Params, Threat)
			&& BodyCovered(World, Feet, EyeHeight, ThreatEye - Side, Params, Threat);
	}

	/** 위협에서 본 방향(수평)이 From에서 To로 옮길 때 바뀌는 각도(도). */
	float BearingChangeDegrees(const FVector& ThreatEye, const FVector& From, const FVector& To)
	{
		const FVector A = (From - ThreatEye).GetSafeNormal2D();
		const FVector B = (To - ThreatEye).GetSafeNormal2D();
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(A, B), -1.0f, 1.0f)));
	}

	/** 다른 원거리 적이 서 있거나 가고 있는 자리. */
	void GatherOccupied(UWorld& World, const APawn& Pawn, const FVector& Center, const float Range, TArray<FVector, TInlineAllocator<16>>& Out)
	{
		for (TActorIterator<APawn> It(&World); It; ++It)
		{
			if (*It == &Pawn || It->IsPlayerControlled()) continue;
			if (FVector::DistSquared(It->GetActorLocation(), Center) < FMath::Square(Range)) Out.Add(It->GetNavAgentLocation());
			FVector Goal;
			if (const APDRangedEnemyController* Other = Cast<APDRangedEnemyController>(It->GetController());
				Other && Other->GetActiveMoveGoal(Goal) && FVector::DistSquared(Goal, Center) < FMath::Square(Range))
			{
				Out.Add(Goal);
			}
		}
	}

	/** 경로를 따라 ExposureStep마다 EyeHeight 눈이 위협 쪽에서 보이는 비율. 도착 직전 구간은 뺀다. */
	float MeasureExposure(const UWorld& World, const TArray<FVector>& Points, const float EyeHeight, const FVector& ThreatEye,
		const FCollisionQueryParams& Params, const AActor* Threat)
	{
		float Total = 0.0f;
		for (int32 Index = 1; Index < Points.Num(); ++Index) Total += FVector::Dist(Points[Index - 1], Points[Index]);
		const float End = Total - 60.0f;
		int32 Samples = 0;
		int32 Exposed = 0;
		float Walked = 0.0f;
		float NextSample = ExposureStep * 0.5f;
		for (int32 Index = 1; Index < Points.Num() && NextSample < End; ++Index)
		{
			const FVector From = Points[Index - 1];
			const FVector To = Points[Index];
			const float Length = FVector::Dist(From, To);
			while (NextSample <= Walked + Length && NextSample < End)
			{
				const FVector Point = FMath::Lerp(From, To, Length > KINDA_SMALL_NUMBER ? (NextSample - Walked) / Length : 0.0f);
				++Samples;
				if (Visible(World, Point + FVector(0.0f, 0.0f, EyeHeight), ThreatEye, Params, Threat)) ++Exposed;
				NextSample += ExposureStep;
			}
			Walked += Length;
		}
		return Samples > 0 ? static_cast<float>(Exposed) / Samples : 0.0f;
	}
}

void PDRangedPositionQuery::GetEyeHeights(const APawn& Pawn, float& OutStanding, float& OutCrouched)
{
	const ACharacter* Character = Cast<ACharacter>(&Pawn);
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	const ACharacter* Defaults = Character ? Character->GetClass()->GetDefaultObject<ACharacter>() : nullptr;
	const float HalfHeight = Defaults && Defaults->GetCapsuleComponent()
		? Defaults->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : (Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 88.0f);
	const float CrouchedHalf = Character && Character->GetCharacterMovement()
		? Character->GetCharacterMovement()->GetCrouchedHalfHeight() : HalfHeight * 0.55f;
	OutStanding = HalfHeight * 2.0f - 12.0f;
	OutCrouched = CrouchedHalf * 2.0f - 10.0f;
}

float PDRangedPositionQuery::GetFlankSide(const FVector& ThreatPoint, const FVector& From, const FVector& Point)
{
	const FVector A = (From - ThreatPoint).GetSafeNormal2D();
	const FVector B = (Point - ThreatPoint).GetSafeNormal2D();
	const float Cross = A.X * B.Y - A.Y * B.X;
	// 거의 같은 방향(약 3° 안)이면 어느 쪽도 아니다.
	return FMath::Abs(Cross) < 0.05f ? 0.0f : FMath::Sign(Cross);
}

bool PDRangedPositionQuery::IsVisibleFrom(const UWorld& World, const FVector& From, const float Height, const FVector& ThreatEye,
	const APawn* Pawn, const AActor* Threat)
{
	return Visible(World, From + FVector(0.0f, 0.0f, Height), ThreatEye, MakeParams(Pawn, Threat), Threat);
}

bool PDRangedPositionQuery::IsShootableFrom(const UWorld& World, const FVector& From, const float Height, const FVector& ThreatEye,
	const APawn* Pawn, const AActor* Threat)
{
	return Shootable(World, From + FVector(0.0f, 0.0f, Height), ThreatEye, MakeParams(Pawn, Threat), Threat);
}

bool PDRangedPositionQuery::IsCoveredFrom(const UWorld& World, const FVector& From, const float Height, const FVector& ThreatEye,
	const APawn* Pawn, const AActor* Threat)
{
	return Covered(World, From + FVector(0.0f, 0.0f, Height), ThreatEye, MakeParams(Pawn, Threat), Threat);
}

PDRangedPositionQuery::FCoverInfo PDRangedPositionQuery::EvaluateCover(const APawn& Pawn, const FVector& Feet, const FVector& ThreatEye,
	const AActor* Threat, const bool bWithPeeks, const float ThreatSpread)
{
	FCoverInfo Info;
	UWorld* World = Pawn.GetWorld();
	if (!World) return Info;
	float StandingEye, CrouchedEye;
	GetEyeHeights(Pawn, StandingEye, CrouchedEye);
	const FCollisionQueryParams Params = MakeParams(&Pawn, Threat);
	Info.bHiddenStanding = BodyCoveredFromSpread(*World, Feet, StandingEye, ThreatEye, ThreatSpread, Params, Threat);
	if (!Info.bHiddenStanding) Info.bHiddenCrouched = BodyCoveredFromSpread(*World, Feet, CrouchedEye, ThreatEye, ThreatSpread, Params, Threat);
	if (!Info.IsHidden() || !bWithPeeks) return Info;

	if (Info.bHiddenCrouched) Info.bCanPeekStand = Shootable(*World, Feet + FVector(0.0f, 0.0f, StandingEye), ThreatEye, Params, Threat);

	// 옆으로 한 걸음 나가 보는 자리. 그 자리까지 NavMesh로 곧게 걸어갈 수 있어야 한다(벽 너머로 맞춰지지 않게).
	UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Navigation) return Info;
	const FVector Forward = (ThreatEye - Feet).GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const float PeekEye = Info.bHiddenCrouched ? CrouchedEye : StandingEye;
	for (const float Side : {-1.0f, 1.0f})
	{
		for (const float Offset : PeekOffsets)
		{
			const FVector Desired = Feet + Right * (Side * Offset);
			FNavLocation Projected;
			if (!Navigation->ProjectPointToNavigation(Desired, Projected, FVector(50.0f, 50.0f, 120.0f))) continue;
			if (FVector::DistSquared2D(Projected.Location, Desired) > FMath::Square(35.0f) || FMath::Abs(Projected.Location.Z - Feet.Z) > 60.0f) continue;
			FVector NavHit;
			if (UNavigationSystemV1::NavigationRaycast(World, Feet, Projected.Location, NavHit)) continue;
			if (!Shootable(*World, Projected.Location + FVector(0.0f, 0.0f, PeekEye), ThreatEye, Params, Threat)) continue;
			if (Side < 0.0f) { Info.bCanPeekLeft = true; Info.PeekLeft = Projected.Location; }
			else { Info.bCanPeekRight = true; Info.PeekRight = Projected.Location; }
			break;
		}
	}
	return Info;
}

bool PDRangedPositionQuery::Find(const FRequest& Request, FResult& OutResult)
{
	const APawn* Pawn = Request.Pawn;
	UWorld* World = Pawn ? Pawn->GetWorld() : nullptr;
	UNavigationSystemV1* Navigation = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	if (!Pawn || !World || !Navigation) return false;

	const FVector Feet = Pawn->GetNavAgentLocation();
	// 후보는 기준점 둘레에서 뽑는다(기본은 발밑). 방향·거리 변화·측면 각도는 지금 자리(발밑)에서 잰다.
	const FVector Center = Request.Origin.IsSet() ? Request.Origin.GetValue() : Feet;
	const FVector ToThreat = (Request.ThreatEye - Feet).GetSafeNormal2D();
	const float CurrentThreatDistance = FVector::Dist2D(Feet, Request.ThreatEye);
	float StandingEye, CrouchedEye;
	GetEyeHeights(*Pawn, StandingEye, CrouchedEye);
	FCollisionQueryParams Params = MakeParams(Pawn, Request.Threat);
	for (const AActor* Ignored : Request.IgnoredActors) Params.AddIgnoredActor(Ignored);
	const FVector Extent(80.0f, 80.0f, 200.0f);
	const float MinDistance = FMath::Max(50.0f, Request.MinDistance);
	const float MaxDistance = FMath::Max(MinDistance + 50.0f, Request.MaxDistance);

	TArray<FVector, TInlineAllocator<16>> Occupied;
	GatherOccupied(*World, *Pawn, Center, MaxDistance + 300.0f, Occupied);

	TArray<FCandidate, TInlineAllocator<32>> Candidates;
	const int32 Samples = FMath::Clamp(Request.Samples, 4, 32);
	const float AngleOffset = FMath::FRandRange(0.0f, 2.0f * PI / Samples);
	for (int32 Index = 0; Index < Samples; ++Index)
	{
		const float Angle = AngleOffset + 2.0f * PI * Index / Samples;
		const float Distance = FMath::FRandRange(MinDistance, MaxDistance);
		const FVector Direction(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f);
		FNavLocation Projected;
		if (!Navigation->ProjectPointToNavigation(Center + Direction * Distance, Projected, Extent)) continue;
		const FVector Point = Projected.Location;
		if (FMath::Abs(Point.Z - Center.Z) > 150.0f) continue;
		if (Occupied.ContainsByPredicate([&](const FVector& Other) { return FVector::DistSquared2D(Other, Point) < FMath::Square(Request.AllyClearance); })) continue;

		const FVector Offset = Point - Feet;
		const float Along = FVector::DotProduct(Offset.GetSafeNormal2D(), ToThreat);
		if (Request.bAvoidApproach && Along > 0.5f) continue;
		const float DistanceChange = FVector::Dist2D(Point, Request.ThreatEye) - CurrentThreatDistance;
		if (DistanceChange < Request.DistanceChangeMin || DistanceChange > Request.DistanceChangeMax) continue;
		const float Bearing = BearingChangeDegrees(Request.ThreatEye, Feet, Point);
		if (Bearing < Request.MinFlankDegrees) continue;
		// 위협에서 본 지금 자리 방향을 기준으로, 후보가 정한 쪽으로 돌아가 있는지.
		if (Request.FlankSide != 0.0f && GetFlankSide(Request.ThreatEye, Feet, Point) * Request.FlankSide < 0.0f) continue;

		const float Nearness = 1.0f - (Point - Center).Size2D() / MaxDistance;
		float Score = 0.0f;
		switch (Request.Goal)
		{
		case EGoal::SeeThreat:
			// 옆으로 비켜 서는 자리를 좋게 친다(같은 선 위에서 앞뒤로만 움직이면 각이 바뀌지 않는다).
			Score = 1.0f - FMath::Abs(Along);
			break;
		case EGoal::HideFromThreat:
			// 위협에서 멀어지는 쪽과 가까운 자리를 좋게 친다.
			Score = 0.6f * (1.0f - (Along + 1.0f) * 0.5f) + 0.4f * Nearness;
			break;
		case EGoal::Cover:
			// 가까운 엄폐를 먼저 본다. 다가가지 않는 질의면 뒤쪽을 조금 더 좋게 친다.
			Score = 0.5f * Nearness + (Request.bAvoidApproach ? 0.2f * (1.0f - (Along + 1.0f) * 0.5f) : 0.0f);
			break;
		case EGoal::FireAtPoint:
			// 가까운 자리를 먼저 본다(쏘던 것을 빨리 잇는다). 옆으로 비키는 자리가 사선을 바꾸기 좋다.
			Score = 0.6f * Nearness + 0.4f * (1.0f - FMath::Abs(Along));
			break;
		}
		Score += Request.FlankPreference * 0.4f * FMath::Min(Bearing / 60.0f, 1.0f);
		Candidates.Add({Point, Score + FMath::FRandRange(0.0f, 0.15f)});
	}
	Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Score > B.Score; });

	// 엄폐 판정과 노출 측정은 비싸서 앞쪽 후보부터 검사하다 몇 개 찾으면 멈추고, 그중 최종 점수가 가장 좋은 곳을 고른다.
	const int32 WantQualified = Request.Goal == EGoal::Cover || Request.ExposurePenalty > 0.0f ? MaxQualified : 1;
	TArray<TPair<FResult, float>, TInlineAllocator<MaxQualified>> Qualified;
	for (const FCandidate& Candidate : Candidates)
	{
		FResult Result;
		Result.Location = Candidate.Location;
		float Score = Candidate.Score;
		// 선 채로 쏠 때의 사선 가까이 아군이 있는 자리는 버린다.
		if (Request.LineClearance > 0.0f && IsLineNearPoints(Candidate.Location + FVector(0.0f, 0.0f, StandingEye), Request.ThreatEye,
			Request.LinePoints, Request.LineClearance, Request.LineClearancePerMeter, Request.LineOvershoot)) continue;
		switch (Request.Goal)
		{
		case EGoal::FireAtPoint:
			if (!HitsNearPoint(*World, Candidate.Location + FVector(0.0f, 0.0f, StandingEye), Request.ThreatEye, Request.PointHitRadius, Params)) continue;
			break;
		case EGoal::SeeThreat:
			if (!Shootable(*World, Candidate.Location + FVector(0.0f, 0.0f, StandingEye), Request.ThreatEye, Params, Request.Threat)) continue;
			break;
		case EGoal::HideFromThreat:
			if (!BodyCoveredFromSpread(*World, Candidate.Location, StandingEye, Request.ThreatEye, Request.ThreatSpread, Params, Request.Threat))
			{
				if (!Request.bAllowCrouchedHide
					|| !BodyCoveredFromSpread(*World, Candidate.Location, CrouchedEye, Request.ThreatEye, Request.ThreatSpread, Params, Request.Threat)) continue;
				Result.bNeedsCrouch = true;
			}
			break;
		case EGoal::Cover:
			Result.Cover = EvaluateCover(*Pawn, Candidate.Location, Request.ThreatEye, Request.Threat, true, Request.ThreatSpread);
			if (!Result.Cover.IsHidden() || (!Request.bAllowCrouchedHide && !Result.Cover.bHiddenStanding)) continue;
			if (Request.bRequirePeek && !Result.Cover.CanPeek()) continue;
			Result.bNeedsCrouch = !Result.Cover.bHiddenStanding;
			if (Result.Cover.CanPeek()) Score += 0.25f;
			break;
		}
		// 경로가 있고 너무 돌아가지 않는 자리만 쓴다. 경로 계산은 가림 검사를 통과한 후보에만 한다.
		const UNavigationPath* Path = Navigation->FindPathToLocationSynchronously(World, Feet, Candidate.Location, const_cast<APawn*>(Pawn));
		if (!Path || !Path->IsValid() || Path->IsPartial()) continue;
		Result.PathLength = Path->GetPathLength();
		if (Result.PathLength > FVector::Dist(Feet, Candidate.Location) * Request.MaxDetourRatio + 100.0f) continue;
		if (Request.ExposurePenalty > 0.0f)
		{
			Result.PathExposure = MeasureExposure(*World, Path->PathPoints, StandingEye * 0.85f, Request.ThreatEye, Params, Request.Threat);
			Score -= Request.ExposurePenalty * Result.PathExposure;
		}
		Qualified.Add({Result, Score});
		if (Qualified.Num() >= WantQualified) break;
	}
	if (Qualified.IsEmpty()) return false;
	const TPair<FResult, float>* Best = &Qualified[0];
	for (const TPair<FResult, float>& Entry : Qualified)
	{
		if (Entry.Value > Best->Value) Best = &Entry;
	}
	OutResult = Best->Key;
	return true;
}

void PDRangedPositionQuery::GatherFriendlyLinePoints(const APawn& Pawn, const AActor* Threat, TArray<FVector>& OutPoints,
	TArray<const AActor*>* OutActors)
{
	OutPoints.Reset();
	if (OutActors) OutActors->Reset();
	UWorld* World = Pawn.GetWorld();
	if (!World) return;
	const APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(Pawn.GetController());
	const UPDAIThreatMemoryComponent* Memory = Controller ? Controller->GetThreatMemory() : nullptr;
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Other = *It;
		if (Other == &Pawn || Other == Threat || !IsValid(Other) || UPDAIThreatMemoryComponent::IsIncapacitated(*Other)) continue;
		const bool bHostile = Memory ? Memory->IsHostile(Other) : Other->IsPlayerControlled();
		if (bHostile) continue;
		OutPoints.Add(Other->GetActorLocation());
		if (OutActors)
		{
			// 몸과 든 물건(총 등)을 함께 담는다.
			OutActors->Add(Other);
			TArray<AActor*> Attached;
			Other->GetAttachedActors(Attached, true, true);
			for (const AActor* Item : Attached) OutActors->Add(Item);
		}
	}
}

bool PDRangedPositionQuery::IsLineNearPoints(const FVector& Eye, const FVector& Point, const TConstArrayView<FVector> Points, const float Clearance,
	const float ClearancePerMeter, const float Overshoot, FVector* OutPoint)
{
	const FVector Line = Point - Eye;
	const float Length = Line.Size();
	if (Length < KINDA_SMALL_NUMBER) return false;
	const FVector Direction = Line / Length;
	for (const FVector& Other : Points)
	{
		const float Along = FVector::DotProduct(Other - Eye, Direction);
		// 눈 바로 옆과 쏘는 곳 한참 너머는 보지 않는다.
		if (Along < 30.0f || Along > Length + Overshoot) continue;
		const FVector Closest = Eye + Direction * Along;
		const float Allowed = Clearance + Along * 0.01f * ClearancePerMeter;
		// 높이: 사선이 몸(서 있는 사람 머리~발) 높이를 지나는가.
		if (FVector::DistSquared2D(Other, Closest) > FMath::Square(Allowed) || FMath::Abs(Other.Z - Closest.Z) > 150.0f) continue;
		if (OutPoint) *OutPoint = Other;
		return true;
	}
	return false;
}

bool PDRangedPositionQuery::CanShootPoint(const APawn& Pawn, const FVector& Eye, const FVector& Point, const float HitRadius, const AActor* Threat,
	const TConstArrayView<const AActor*> Ignored)
{
	const UWorld* World = Pawn.GetWorld();
	if (!World) return false;
	FCollisionQueryParams Params = MakeParams(&Pawn, Threat);
	for (const AActor* Actor : Ignored) Params.AddIgnoredActor(Actor);
	return HitsNearPoint(*World, Eye, Point, HitRadius, Params);
}

void PDRangedPositionQuery::FindHidingSpots(const APawn& Searcher, const FVector& Center, const float Radius, const int32 MaxSpots,
	TArray<FVector>& OutSpots, const float MinSeparation)
{
	OutSpots.Reset();
	UWorld* World = Searcher.GetWorld();
	UNavigationSystemV1* Navigation = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	if (!World || !Navigation || MaxSpots <= 0) return;
	FVector Eye;
	FRotator EyeRotation;
	Searcher.GetActorEyesViewPoint(Eye, EyeRotation);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDRangedHidingSpots), true, &Searcher);
	TArray<AActor*> Attached;
	Searcher.GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	FNavLocation CenterOnNav;
	const FVector Base = Navigation->ProjectPointToNavigation(Center, CenterOnNav, FVector(200.0f, 200.0f, 300.0f)) ? CenterOnNav.Location : Center;
	const float MaxRadius = FMath::Max(Radius, 200.0f);

	// 두 바퀴(가까운 고리, 먼 고리)로 뽑는다. 사람이 숨어도 보이지 않는(가슴·머리 높이가 모두 가려지는) 자리만 남긴다.
	constexpr int32 SamplesPerRing = 12;
	TArray<TPair<FVector, float>, TInlineAllocator<24>> Hidden;
	const float AngleOffset = FMath::FRandRange(0.0f, 2.0f * PI / SamplesPerRing);
	for (int32 Ring = 0; Ring < 2; ++Ring)
	{
		for (int32 Index = 0; Index < SamplesPerRing; ++Index)
		{
			const float Angle = AngleOffset + 2.0f * PI * (Index + Ring * 0.5f) / SamplesPerRing;
			const float Distance = Ring == 0 ? FMath::FRandRange(150.0f, MaxRadius * 0.5f) : FMath::FRandRange(MaxRadius * 0.5f, MaxRadius);
			FNavLocation Projected;
			if (!Navigation->ProjectPointToNavigation(Base + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f) * Distance, Projected,
				FVector(80.0f, 80.0f, 200.0f))) continue;
			const FVector Point = Projected.Location;
			if (FMath::Abs(Point.Z - Base.Z) > 150.0f) continue;
			FHitResult Hit;
			const bool bChestHidden = World->LineTraceSingleByChannel(Hit, Eye, Point + FVector(0.0f, 0.0f, 100.0f), ECC_Visibility, Params);
			const bool bHeadHidden = bChestHidden && World->LineTraceSingleByChannel(Hit, Eye, Point + FVector(0.0f, 0.0f, 150.0f), ECC_Visibility, Params);
			if (!bHeadHidden) continue;
			Hidden.Add({Point, FVector::DistSquared2D(Point, Searcher.GetActorLocation())});
		}
	}
	Hidden.Sort([](const TPair<FVector, float>& A, const TPair<FVector, float>& B) { return A.Value < B.Value; });
	for (const TPair<FVector, float>& Entry : Hidden)
	{
		if (OutSpots.ContainsByPredicate([&](const FVector& Spot) { return FVector::DistSquared2D(Spot, Entry.Key) < FMath::Square(MinSeparation); })) continue;
		OutSpots.Add(Entry.Key);
		if (OutSpots.Num() >= MaxSpots) break;
	}
}
