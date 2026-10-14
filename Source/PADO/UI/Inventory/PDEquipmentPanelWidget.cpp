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

	if (Button_Stats) Button_Stats->SetVisibility(ESlateVisibility::Collapsed);
	const TArray<UPDEquipmentSlotWidget*> WearSlots = { Slot_Headwear.Get(), Slot_UpperBody.Get(), Slot_Backpack.Get() };
	const TCHAR* Names[] = { TEXT("Equipment.Headwear"), TEXT("Equipment.BodyArmor"), TEXT("Equipment.Backpack") };
	for (int32 Index = 0; Index < WearSlots.Num(); ++Index)
	{
		WearSlots[Index]->Configure(Index + 2, PDInventoryUI::GetText(Names[Index]));
		WearSlots[Index]->SetVisibility(ESlateVisibility::Visible);
	}

	Slot_PrimaryWeapon->Configure(0, PDInventoryUI::GetText(TEXT("Equipment.Primary")));
	Slot_SecondaryWeapon->Configure(1, PDInventoryUI::GetText(TEXT("Equipment.Secondary")));
}

void UPDEquipmentPanelWidget::SetScreen(UPDInventoryScreenWidget* InScreen)
{
	for (UPDEquipmentSlotWidget* SlotWidget : GetEquipmentSlots())
	{
		SlotWidget->SetScreen(InScreen);
	}
}

void UPDEquipmentPanelWidget::Refresh(const UPDInventoryComponent& Inventory)
{
	for (UPDEquipmentSlotWidget* SlotWidget : GetEquipmentSlots())
	{
		FPDItemInstance Item;
		const int32 EquipmentSlot = SlotWidget->GetEquipmentSlot();
		const bool bOccupied = Inventory.GetEquippedItem(EquipmentSlot, Item);
		SlotWidget->SetItem(bOccupied ? &Item : nullptr, Inventory.GetSelectedEquipmentSlot() == EquipmentSlot);
	}
}

TArray<UPDEquipmentSlotWidget*, TInlineAllocator<5>> UPDEquipmentPanelWidget::GetEquipmentSlots() const
{
	return { Slot_PrimaryWeapon.Get(), Slot_SecondaryWeapon.Get(), Slot_Headwear.Get(), Slot_UpperBody.Get(),
		Slot_Backpack.Get() };
}

