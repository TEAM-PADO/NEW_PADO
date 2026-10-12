// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDEquipmentPanelWidget.h"

#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "UI/Inventory/PDEquipmentSlotWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDEquipmentPanelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (Text_PanelTitle)
	{
		Text_PanelTitle->SetText(PDInventoryUI::GetText(TEXT("Equipment.Title")));
	}

	for (UWidget* Unused : { Slot_Headwear.Get(), Slot_Backpack.Get(), Slot_UpperBody.Get(), Slot_LowerBody.Get(), Slot_FootWear.Get(), static_cast<UWidget*>(Button_Stats.Get()) })
	{
		if (Unused)
		{
			Unused->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	Slot_PrimaryWeapon->Configure(0, PDInventoryUI::GetText(TEXT("Equipment.Primary")));
	Slot_SecondaryWeapon->Configure(1, PDInventoryUI::GetText(TEXT("Equipment.Secondary")));
}

void UPDEquipmentPanelWidget::SetScreen(UPDInventoryScreenWidget* InScreen)
{
	for (UPDEquipmentSlotWidget* SlotWidget : GetWeaponSlots())
	{
		SlotWidget->SetScreen(InScreen);
	}
}

void UPDEquipmentPanelWidget::Refresh(const UPDInventoryComponent& Inventory)
{
	for (UPDEquipmentSlotWidget* SlotWidget : GetWeaponSlots())
	{
		FPDItemInstance Item;
		const int32 EquipmentSlot = SlotWidget->GetEquipmentSlot();
		const bool bOccupied = Inventory.GetEquippedItem(EquipmentSlot, Item);
		SlotWidget->SetItem(bOccupied ? &Item : nullptr, Inventory.GetSelectedEquipmentSlot() == EquipmentSlot);
	}
}

TArray<UPDEquipmentSlotWidget*, TInlineAllocator<2>> UPDEquipmentPanelWidget::GetWeaponSlots() const
{
	return { Slot_PrimaryWeapon.Get(), Slot_SecondaryWeapon.Get() };
}

