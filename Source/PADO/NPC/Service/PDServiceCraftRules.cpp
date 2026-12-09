#include "NPC/Service/PDServiceCraftRules.h"

#include "Inventory/PDInventoryComponent.h"
#include "Inventory/Struct/PDInventoryServiceTransaction.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "NPC/Service/Struct/PDServiceItemData.h"

FPDServiceCraftRecipe FPDServiceCraftRecipe::Evaluate(const FPDServiceItemData& Row, const UPDItemCatalog& Catalog,
	const UPDInventoryComponent& Inventory)
{
	const UPDItemDefinition* Output = Catalog.FindDefinition(Row.ItemId);
	if (!Output || Row.CraftYield <= 0 || Row.Materials.IsEmpty()) return {};

	FPDServiceCraftRecipe Recipe;
	Recipe.MaterialBatchLimit = MAX_int32;
	Recipe.AvailableMaterialBatches = MAX_int32;
	Recipe.Materials.Reserve(Row.Materials.Num());
	TSet<FGameplayTag> Seen;
	for (const FPDServiceIngredient& Ingredient : Row.Materials)
	{
		const UPDItemDefinition* Definition = Catalog.FindDefinition(Ingredient.ItemId);
		if (!Definition || Ingredient.Count <= 0 || Seen.Contains(Ingredient.ItemId)) return {};
		Seen.Add(Ingredient.ItemId);

		const FMaterial& Material = Recipe.Materials.Add_GetRef({Ingredient.ItemId, Definition, Ingredient.Count,
			Inventory.CountByItemId(Ingredient.ItemId), Inventory.CountInStash(Ingredient.ItemId),
			Inventory.GetSafePocket().CountByItemId(Ingredient.ItemId)});
		Recipe.MaterialBatchLimit = FMath::Min(Recipe.MaterialBatchLimit, MAX_int32 / Material.PerBatch);
		Recipe.AvailableMaterialBatches = FMath::Min<int64>(Recipe.AvailableMaterialBatches, Material.Owned() / Material.PerBatch);
	}
	const int64 GrantLimit = FMath::Clamp<int64>(int64(Output->MaxStackSize) * FPDInventoryServiceTransaction::MaxGrantStacks, 0, MAX_int32);
	Recipe.MaximumBatches = FMath::Min3(Recipe.MaterialBatchLimit, Recipe.AvailableMaterialBatches, int32(GrantLimit / Row.CraftYield));
	return Recipe;
}
