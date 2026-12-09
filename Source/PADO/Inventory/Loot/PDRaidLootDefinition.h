#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Inventory/PDItemContainer.h"
#include "PDRaidLootDefinition.generated.h"

class UPDItemCatalog;

USTRUCT(BlueprintType)
struct PADO_API FPDRaidLootGoal
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (Categories = "Item.Id"))
	FGameplayTag ItemId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "1"))
	int32 GoalPerPlayer = 1;
	/** Box kinds (APDLootBoxActor::LootKind) this item is placed in first. Empty = any box. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<FName> PreferredKinds;
};

USTRUCT(BlueprintType)
struct PADO_API FPDRaidLootZone
{
	GENERATED_BODY()
	/** Matches a zone ID in the level's loot layout. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName ZoneId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (TitleProperty = "ItemId"))
	TArray<FPDRaidLootGoal> Items;
	/**
	 * Crate-point cap for 1-4 starting players. Empty = every eligible point spawns (old behaviour).
	 * With four entries, that many of the zone's eligible points are drawn at random each raid.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<int32> BoxCountByPlayers;

	/** 0 = no cap. */
	int32 GetBoxCount(int32 StartingPlayers) const
	{
		return BoxCountByPlayers.Num() == 4 && StartingPlayers >= 1 && StartingPlayers <= 4 ? BoxCountByPlayers[StartingPlayers - 1] : 0;
	}
};

/** One map's shared loot budget. Quantities are fixed at raid start, before any player can loot. */
UCLASS(BlueprintType)
class PADO_API UPDRaidLootDefinition : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0.01"))
	float SupplyMultiplier = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (TitleProperty = "ZoneId"))
	TArray<FPDRaidLootZone> Zones;
	/** Capped zones avoid drawing two crate points closer than this, while enough points remain. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0.0", Units = "m"))
	double PointMinSpacingMeters = 4.0;
	/** Chance that an item with PreferredKinds goes to a matching box first. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PreferredKindChance = 0.8f;

	bool ValidateBudget(const UPDItemCatalog* Catalog, FString& OutError) const;
	/** Random bundles preserve the zone budget. Unfillable empty shells are removed by placement. Failure is atomic. */
	bool PopulateZone(FName ZoneId, int32 StartingPlayers, const UPDItemCatalog& Catalog,
		FRandomStream& Random, TArray<FPDItemContainer>& Containers, FString& OutError,
		TConstArrayView<FName> ContainerKinds = TConstArrayView<FName>()) const;
	/**
	 * Draws Count of the points for a capped zone: guaranteed ones first, then a shuffled pick that
	 * skips points within MinSpacingCm of an already drawn one, relaxing the spacing only when it runs short.
	 */
	static void SelectBoxPoints(TConstArrayView<FVector> Locations, TConstArrayView<bool> Guaranteed, int32 Count,
		double MinSpacingCm, FRandomStream& Random, TArray<int32>& OutIndices);
	/** With a catalog, ammunition rounds up to whole compatible magazines. Material totals are unchanged. */
	bool GetQuantity(const FPDRaidLootGoal& Goal, int32 StartingPlayers, int32& OutQuantity,
		const UPDItemCatalog* Catalog = nullptr) const;
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
