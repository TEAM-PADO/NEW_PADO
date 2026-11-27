#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"

class UPDInventoryComponent;
class UPDItemCatalog;
class UPDItemDefinition;
struct FPDServiceItemData;

/** Shared recipe evaluation for the crafting screen and the authoritative transaction. */
struct FPDServiceCraftRecipe
{
	struct FMaterial
	{
		FGameplayTag ItemId;
		const UPDItemDefinition* Definition = nullptr;
		int32 PerBatch = 0;
		int32 Carried = 0;
		int32 Stashed = 0;

		int64 Owned() const { return int64(Carried) + Stashed; }
		int64 Required(int32 Batches) const { return int64(PerBatch) * Batches; }
		int64 Shortage(int32 Batches) const { return FMath::Max<int64>(0, Required(Batches) - Owned()); }
	};

	TArray<FMaterial> Materials;
	int32 MaterialBatchLimit = 0;
	int32 AvailableMaterialBatches = 0;
	int32 MaximumBatches = 0;

	bool IsValid() const { return MaterialBatchLimit > 0; }
	bool IsMissingMaterials() const { return IsValid() && AvailableMaterialBatches == 0; }
	static FPDServiceCraftRecipe Evaluate(const FPDServiceItemData& Row, const UPDItemCatalog& Catalog,
		const UPDInventoryComponent& Inventory);
};
