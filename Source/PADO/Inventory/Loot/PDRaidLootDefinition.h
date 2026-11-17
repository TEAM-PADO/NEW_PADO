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

	bool ValidateBudget(const UPDItemCatalog* Catalog, FString& OutError) const;
	/** Random bundles preserve the zone budget. Unfillable empty shells are removed by placement. Failure is atomic. */
	bool PopulateZone(FName ZoneId, int32 StartingPlayers, const UPDItemCatalog& Catalog,
		FRandomStream& Random, TArray<FPDItemContainer>& Containers, FString& OutError) const;
	/** With a catalog, ammunition rounds up to whole compatible magazines. Material totals are unchanged. */
	bool GetQuantity(const FPDRaidLootGoal& Goal, int32 StartingPlayers, int32& OutQuantity,
		const UPDItemCatalog* Catalog = nullptr) const;
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
