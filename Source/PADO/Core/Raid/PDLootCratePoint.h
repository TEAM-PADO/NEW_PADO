#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDLootCratePoint.generated.h"

class APDLootBoxActor;
class USceneComponent;

/**
 * A crate position placed directly in a raid level. Like placed enemies, it only takes part when the
 * confirmed starting party is at least MinimumStartingPlayers, and luck points roll SpawnChance once per raid.
 * The loot placement component spawns the box and fills it from the map's zone budget.
 */
UCLASS(meta = (DisplayName = "PADO Loot Crate Point"))
class PADO_API APDLootCratePoint : public AActor
{
	GENERATED_BODY()

public:
	APDLootCratePoint();

	/** 1 = base point (always), 2-4 = party-size points. */
	UPROPERTY(EditInstanceOnly, Category = "Loot|Crate", meta = (ClampMin = "1", ClampMax = "4"))
	int32 MinimumStartingPlayers = 1;

	/** 1 = always. Lower values make a luck point that is rolled once per raid. */
	UPROPERTY(EditInstanceOnly, Category = "Loot|Crate", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SpawnChance = 1.0f;

	/** Empty uses the level's loot zone layout at this location. */
	UPROPERTY(EditInstanceOnly, Category = "Loot|Crate")
	FName ZoneOverride;

	UPROPERTY(EditAnywhere, Category = "Loot|Crate")
	TSoftClassPtr<APDLootBoxActor> BoxClass;

	/** Deterministic per raid and point, so duplicate start notifications agree. */
	bool ShouldSpawn(const FGuid& RaidId, int32 StartingPlayers) const;

	USceneComponent* GetPlacementComponent() const { return Placement; }

private:
	UPROPERTY(VisibleAnywhere, Category = "Loot|Crate")
	TObjectPtr<USceneComponent> Placement;
};
