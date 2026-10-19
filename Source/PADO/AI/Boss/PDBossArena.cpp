#include "PDBossArena.h"

#include "Components/BoxComponent.h"

APDBossArena::APDBossArena()
{
	PrimaryActorTick.bCanEverTick = false;
	ArenaBox = CreateDefaultSubobject<UBoxComponent>(TEXT("ArenaBox"));
	SetRootComponent(ArenaBox);
	ArenaBox->SetBoxExtent(FVector(5000.0f, 5000.0f, 500.0f));
	ArenaBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ArenaBox->SetHiddenInGame(true);
}

bool APDBossArena::ContainsLocation2D(const FVector& Location) const
{
	const FVector Local = ArenaBox->GetComponentTransform().InverseTransformPosition(Location);
	const FVector Extent = ArenaBox->GetUnscaledBoxExtent();
	return FMath::Abs(Local.X) <= Extent.X && FMath::Abs(Local.Y) <= Extent.Y;
}
