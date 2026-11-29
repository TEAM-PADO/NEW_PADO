#pragma once

#include "Inventory/Struct/PDInventoryServiceTransaction.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "NPC/Service/Struct/PDServiceItemData.h"

/** One purchase unit and its price. Server grants and every shop preview use these rules. */
struct FPDServicePurchaseUnit
{
	int32 Items = 0;
	int32 Price = 0;
	int32 Maximum = 0;
	bool IsValid() const { return Items > 0 && Price > 0 && Maximum > 0; }
	static FPDServicePurchaseUnit Resolve(const UPDItemCatalog& Catalog, const FPDServiceItemData& Row)
	{
		const auto* Definition = Catalog.FindDefinition(Row.ItemId);
		const int32 Bundle = Catalog.FindBundleSize(Row.ItemId);
		const int64 BundlePrice = int64(Row.BuyPrice) * Bundle;
		if (!Definition || Bundle < 1 || BundlePrice <= 0 || BundlePrice > MAX_int32) return {};
		return {Bundle, int32(BundlePrice), int32(FMath::Min<int64>(MAX_int32,
			int64(Definition->MaxStackSize) * FPDInventoryServiceTransaction::MaxGrantStacks / Bundle))};
	}
};
