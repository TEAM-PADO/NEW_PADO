#include "PDZombieSubsystem.h"

#include "PDZombie.h"
#include "PDZombieController.h"
#include "PDZombieBalanceData.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "NavigationData.h"
#include "NavigationSystem.h"

UPDZombieSubsystem* UPDZombieSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UPDZombieSubsystem>() : nullptr;
}

bool UPDZombieSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UPDZombieSubsystem::Register(APDZombie& Zombie)
{
	Zombies.RemoveAll([](const TWeakObjectPtr<APDZombie>& Entry) { return !Entry.IsValid(); });
	Zombies.AddUnique(&Zombie);
}

void UPDZombieSubsystem::Unregister(APDZombie& Zombie)
{
	Zombies.RemoveAll([&Zombie](const TWeakObjectPtr<APDZombie>& Entry) { return !Entry.IsValid() || Entry.Get() == &Zombie; });
	HidePoints.Remove(&Zombie);
}

int32 UPDZombieSubsystem::GetZombieCount() const
{
	return Zombies.FilterByPredicate([](const TWeakObjectPtr<APDZombie>& Entry) { return Entry.IsValid(); }).Num();
}

namespace PDZombieHideRules
{
	/** 좀비 주변 고리 수와 고리마다 후보 수. 고리 반경은 찾는 반경을 고르게 나눈다. */
	constexpr int32 RingCount = 3;
	constexpr int32 PointsPerRing = 8;
	/** 다른 좀비가 잡은 자리와 이 거리 안이면 고르지 않는다(한곳에 뭉쳐 숨지 않게). */
	constexpr float Spacing = 200.0f;
	/** 걸어갈 수 있는지 확인할 최대 후보 수(경로 조회 비용 제한). */
	constexpr int32 MaxPathTests = 3;
	/** 머리 높이는 캡슐 꼭대기보다 조금 아래로 본다. */
	constexpr float HeadInset = 10.0f;
	const FVector ProjectExtent(150.0, 150.0, 250.0);

	FVector GetEyeLocation(const AActor& Target)
	{
		const APawn* Pawn = Cast<APawn>(&Target);
		return Pawn ? Pawn->GetPawnViewLocation() : Target.GetActorLocation();
	}

	bool IsPointHidden(const UWorld& World, const FVector& Eye, const FVector& Feet, const float HalfHeight, const FCollisionQueryParams& Params)
	{
		const FVector Chest = Feet + FVector(0.0, 0.0, HalfHeight);
		const FVector Head = Feet + FVector(0.0, 0.0, HalfHeight * 2.0f - HeadInset);
		return World.LineTraceTestByChannel(Eye, Chest, ECC_Visibility, Params) &&
			World.LineTraceTestByChannel(Eye, Head, ECC_Visibility, Params);
	}
}

FCollisionQueryParams UPDZombieSubsystem::MakeSightParams(const AActor& Target) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDZombieHide), false, &Target);
	for (const TWeakObjectPtr<APDZombie>& Entry : Zombies)
	{
		if (const APDZombie* Other = Entry.Get()) Params.AddIgnoredActor(Other);
	}
	return Params;
}

int32 UPDZombieSubsystem::PickHiddenPoint(const UWorld& World, const FVector& Eye, const TArray<FVector>& Candidates, const int32 StartIndex,
	const float HalfHeight, const TArray<FVector>& Taken, const float Spacing, const FCollisionQueryParams& Params)
{
	for (int32 Index = FMath::Max(0, StartIndex); Index < Candidates.Num(); ++Index)
	{
		const FVector& Point = Candidates[Index];
		const bool bTaken = Taken.ContainsByPredicate([&Point, Spacing](const FVector& Other)
		{
			return FVector::DistSquared(Point, Other) <= FMath::Square(Spacing);
		});
		if (!bTaken && PDZombieHideRules::IsPointHidden(World, Eye, Point, HalfHeight, Params)) return Index;
	}
	return INDEX_NONE;
}

bool UPDZombieSubsystem::IsHidePointValid(const APDZombie& Zombie, const AActor& Target, const FVector& Point) const
{
	const UWorld* World = GetWorld();
	return World && PDZombieHideRules::IsPointHidden(*World, PDZombieHideRules::GetEyeLocation(Target), Point,
		Zombie.GetSimpleCollisionHalfHeight(), MakeSightParams(Target));
}

void UPDZombieSubsystem::ReleaseHidePoint(const APDZombie& Zombie)
{
	HidePoints.Remove(&Zombie);
}

bool UPDZombieSubsystem::FindHidePoint(const APDZombie& Zombie, const AActor& Target, const float SearchRadius, FVector& OutPoint)
{
	HidePoints.Remove(&Zombie);
	UWorld* World = GetWorld();
	UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Navigation || SearchRadius <= 0.0f) return false;
	const FVector Start = Zombie.GetNavAgentLocation();
	const ANavigationData* NavData = Navigation->GetNavDataForProps(Zombie.GetNavAgentPropertiesRef(), Start);
	if (!NavData) return false;

	// 지금 선 자리부터, 좀비 주변 고리를 돌며 내비 위 후보를 모은다. 고리마다 각도를 어긋나게 둔다.
	TArray<FVector> Candidates;
	auto AddCandidate = [&](const FVector& Point)
	{
		FNavLocation Projected;
		if (Navigation->ProjectPointToNavigation(Point, Projected, PDZombieHideRules::ProjectExtent, NavData)) Candidates.Add(Projected.Location);
	};
	AddCandidate(Start);
	for (int32 Ring = 0; Ring < PDZombieHideRules::RingCount; ++Ring)
	{
		const float Radius = SearchRadius * static_cast<float>(Ring + 1) / PDZombieHideRules::RingCount;
		for (int32 Index = 0; Index < PDZombieHideRules::PointsPerRing; ++Index)
		{
			const float Radians = UE_TWO_PI * (Index + Ring * 0.5f) / PDZombieHideRules::PointsPerRing;
			AddCandidate(Start + FVector(FMath::Cos(Radians), FMath::Sin(Radians), 0.0f) * Radius);
		}
	}
	Candidates.Sort([&Start](const FVector& A, const FVector& B) { return FVector::DistSquared(A, Start) < FVector::DistSquared(B, Start); });

	TArray<FVector> Taken;
	for (auto It = HidePoints.CreateIterator(); It; ++It)
	{
		if (It.Key().IsValid()) Taken.Add(It.Value());
		else It.RemoveCurrent();
	}
	const FVector Eye = PDZombieHideRules::GetEyeLocation(Target);
	const FCollisionQueryParams Params = MakeSightParams(Target);
	const float HalfHeight = Zombie.GetSimpleCollisionHalfHeight();
	int32 Index = 0;
	for (int32 PathTests = 0; PathTests < PDZombieHideRules::MaxPathTests; ++PathTests)
	{
		Index = PickHiddenPoint(*World, Eye, Candidates, Index, HalfHeight, Taken, PDZombieHideRules::Spacing, Params);
		if (Index == INDEX_NONE) return false;
		FPathFindingQuery Query(&Zombie, *NavData, Start, Candidates[Index]);
		Query.SetAllowPartialPaths(false);
		if (Navigation->TestPathSync(Query))
		{
			OutPoint = Candidates[Index];
			HidePoints.Add(&Zombie, OutPoint);
			return true;
		}
		++Index;
	}
	return false;
}

bool UPDZombieSubsystem::GetApproachPoint(const APDZombie& Zombie, const AActor& Target, FVector& OutPoint) const
{
	const UPDZombieBalanceData& Balance = UPDZombieBalanceData::Get();
	const FVector TargetLocation = Target.GetActorLocation();
	if (FVector::DistSquared2D(Zombie.GetActorLocation(), TargetLocation) <= FMath::Square(Balance.SurroundEngageDistance)) return false;
	TArray<FVector> Locations;
	int32 Self = INDEX_NONE;
	for (const TWeakObjectPtr<APDZombie>& Entry : Zombies)
	{
		const APDZombie* Other = Entry.Get();
		if (!Other || !Other->IsAlive()) continue;
		const APDZombieController* AI = Cast<APDZombieController>(Other->GetController());
		if (!AI || AI->GetTarget() != &Target) continue;
		if (Other == &Zombie) Self = Locations.Num();
		Locations.Add(Other->GetActorLocation());
	}
	if (Self == INDEX_NONE || Locations.Num() < 2) return false;
	TArray<FVector> Directions;
	ComputeApproachDirections(TargetLocation, Locations, Directions);
	OutPoint = TargetLocation + Directions[Self] * Balance.SurroundRadius;
	return true;
}

void UPDZombieSubsystem::ComputeApproachDirections(const FVector& TargetLocation, const TArray<FVector>& ChaserLocations,
	TArray<FVector>& OutDirections)
{
	const int32 Count = ChaserLocations.Num();
	OutDirections.SetNum(Count);
	if (Count == 0) return;
	TArray<float> Angles;
	Angles.SetNum(Count);
	FVector Mean = FVector::ZeroVector;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		FVector Direction = (ChaserLocations[Index] - TargetLocation).GetSafeNormal2D();
		if (Direction.IsNearlyZero()) Direction = FVector::ForwardVector;
		Mean += Direction;
		Angles[Index] = FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X));
	}
	const float Center = Mean.IsNearlyZero() ? Angles[0] : FMath::RadiansToDegrees(FMath::Atan2(Mean.Y, Mean.X));
	TArray<int32> Order;
	for (int32 Index = 0; Index < Count; ++Index) Order.Add(Index);
	Order.Sort([&Angles, Center](const int32 A, const int32 B)
	{
		return FMath::FindDeltaAngleDegrees(Center, Angles[A]) < FMath::FindDeltaAngleDegrees(Center, Angles[B]);
	});
	const UPDZombieBalanceData& Balance = UPDZombieBalanceData::Get();
	const float Step = Count > 1 ? FMath::Min(Balance.SurroundMaxStepDegrees, Balance.SurroundMaxArcDegrees / static_cast<float>(Count - 1)) : 0.0f;
	for (int32 Rank = 0; Rank < Count; ++Rank)
	{
		const float Radians = FMath::DegreesToRadians(Center + (Rank - (Count - 1) * 0.5f) * Step);
		OutDirections[Order[Rank]] = FVector(FMath::Cos(Radians), FMath::Sin(Radians), 0.0f);
	}
}
