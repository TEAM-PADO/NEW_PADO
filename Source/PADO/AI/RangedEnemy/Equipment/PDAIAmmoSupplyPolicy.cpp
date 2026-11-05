#include "PDAIAmmoSupplyPolicy.h"

#include "PDAIEquipmentPreset.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemAmmoTrait.h"

void UPDAIAmmoSupplyPolicy::RefillAmmo(UPDInventoryComponent& Inventory, const TArray<FPDAIStartingItem>& StartingItems) const
{
	const UPDItemCatalog* Catalog = Inventory.GetCatalog();
	if (!Catalog) return;
	TMap<FGameplayTag, int64> Targets;
	for (const FPDAIStartingItem& Supply : StartingItems)
	{
		const UPDItemDefinition* Definition = Supply.Definition ? Catalog->FindDefinition(Supply.Definition->ItemId) : nullptr;
		if (Supply.Quantity > 0 && Definition && Definition->FindTrait<UPDItemAmmoTrait>())
		{
			Targets.FindOrAdd(Definition->ItemId) += Supply.Quantity;
		}
	}
	for (const TPair<FGameplayTag, int64>& Target : Targets)
	{
		const int64 Missing = Target.Value - Inventory.CountByItemId(Target.Key);
		if (Missing > 0 && Missing <= MAX_int32)
		{
			// 공용 슬롯·무게·권한 검사를 그대로 따른다. 담지 못하면 생성하지 않고 다음 재고 변경 때 다시 시도한다.
			Inventory.ServerCreateItem(Target.Key, static_cast<int32>(Missing));
		}
	}
}
