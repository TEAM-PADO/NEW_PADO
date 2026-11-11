#include "PDZombieSubsystem.h"

#include "PDZombie.h"
#include "PDZombieController.h"
#include "Engine/World.h"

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
}

int32 UPDZombieSubsystem::GetZombieCount() const
{
	return Zombies.FilterByPredicate([](const TWeakObjectPtr<APDZombie>& Entry) { return Entry.IsValid(); }).Num();
}

bool UPDZombieSubsystem::GetApproachPoint(const APDZombie& Zombie, const AActor& Target, FVector& OutPoint) const
{
	const FVector TargetLocation = Target.GetActorLocation();
	if (FVector::DistSquared2D(Zombie.GetActorLocation(), TargetLocation) <= FMath::Square(EngageDistance)) return false;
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
	OutPoint = TargetLocation + Directions[Self] * ApproachRadius;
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
	const float Step = Count > 1 ? FMath::Min(MaxStepDegrees, MaxArcDegrees / static_cast<float>(Count - 1)) : 0.0f;
	for (int32 Rank = 0; Rank < Count; ++Rank)
	{
		const float Radians = FMath::DegreesToRadians(Center + (Rank - (Count - 1) * 0.5f) * Step);
		OutDirections[Order[Rank]] = FVector(FMath::Cos(Radians), FMath::Sin(Radians), 0.0f);
	}
}
