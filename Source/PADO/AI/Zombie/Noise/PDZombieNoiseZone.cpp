#include "PDZombieNoiseZone.h"

#include "PDZombieNoiseSubsystem.h"
#include "PDZombieSpawnPoint.h"
#include "Components/BoxComponent.h"

APDZombieNoiseZone::APDZombieNoiseZone()
{
	PrimaryActorTick.bCanEverTick = false;
	Bounds = CreateDefaultSubobject<UBoxComponent>(TEXT("Bounds"));
	RootComponent = Bounds;
	Bounds->SetBoxExtent(FVector(1000.0f, 1000.0f, 300.0f));
	Bounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Bounds->SetHiddenInGame(true);
	Bounds->ShapeColor = FColor::Orange;
}

void APDZombieNoiseZone::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		if (UPDZombieNoiseSubsystem* Noise = UPDZombieNoiseSubsystem::Get(this)) Noise->RegisterZone(*this);
	}
}

void APDZombieNoiseZone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UPDZombieNoiseSubsystem* Noise = UPDZombieNoiseSubsystem::Get(this)) Noise->UnregisterZone(*this);
	Super::EndPlay(EndPlayReason);
}

bool APDZombieNoiseZone::ContainsPoint(const FVector& WorldLocation) const
{
	const FVector Local = Bounds->GetComponentTransform().InverseTransformPosition(WorldLocation);
	const FVector Extent = Bounds->GetUnscaledBoxExtent();
	return FMath::Abs(Local.X) <= Extent.X && FMath::Abs(Local.Y) <= Extent.Y && FMath::Abs(Local.Z) <= Extent.Z;
}

float APDZombieNoiseZone::GetVolume() const
{
	const FVector Size = Bounds->GetScaledBoxExtent() * 2.0f;
	return Size.X * Size.Y * Size.Z;
}

void APDZombieNoiseZone::SetSpawnPoints(const TArray<APDZombieSpawnPoint*>& Points)
{
	SpawnPoints.Reset();
	for (APDZombieSpawnPoint* Point : Points) SpawnPoints.Add(Point);
}
