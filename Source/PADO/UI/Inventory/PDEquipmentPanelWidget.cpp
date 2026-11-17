// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDEquipmentPanelWidget.h"

#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "UI/Inventory/PDEquipmentSlotWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ContentWidget.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/UniformGridSlot.h"
#include "UI/Inventory/PDInventoryLayout.h"
#include "UI/Inventory/PDInventoryUISettings.h"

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
	if (PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout) return;

	if (GetWidgetFromName(TEXT("EquipmentSafePocketHost")))
	{
		SetCellSize(PDInventoryUI::GetPresentation(this).CellSize);
		return;
	}
	UScrollBox* Slots = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("EquipmentSlotsScroll"));
	Slots->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
	Slots->SetAllowOverscroll(false);
	const TArray<UPDEquipmentSlotWidget*> OrderedSlots = {Slot_Headwear, Slot_Backpack, Slot_UpperBody, Slot_PrimaryWeapon, Slot_SecondaryWeapon};
	for (UPDEquipmentSlotWidget* SlotWidget : OrderedSlots)
	{
		SlotWidget->RemoveFromParent();
		UScrollBoxSlot* Entry = Cast<UScrollBoxSlot>(Slots->AddChild(SlotWidget));
		Entry->SetHorizontalAlignment(HAlign_Left);
		Entry->SetPadding(FMargin(0, 0, 0, PDInventoryUI::GetPresentation(this).SectionSpacing));
	}
	if (Text_PanelTitle)
		WidgetTree->RootWidget = PDInventoryLayout::MakePanel(*WidgetTree, *Text_PanelTitle, *Slots, PDInventoryUI::GetTheme(this), bApplyUITheme);
	SetCellSize(PDInventoryUI::GetPresentation(this).CellSize);
}

void UPDEquipmentPanelWidget::SetSafePocketContent(UWidget* Content)
{
	if (auto* Host = Cast<UContentWidget>(GetWidgetFromName(TEXT("EquipmentSafePocketHost")))) Host->SetContent(Content);
}

void UPDEquipmentPanelWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (!bApplyUITheme || PDInventoryUI::GetPresentation(this).bPreserveAuthoredLayout) return;
	if (Text_PanelTitle)
		if (UBorder* Frame = GetWidgetFromName(TEXT("EquipmentAuthoredFrame")) ? Cast<UBorder>(GetWidgetFromName(TEXT("EquipmentAuthoredFrame"))) : Cast<UBorder>(WidgetTree->RootWidget))
			PDInventoryLayout::ApplyPanelTheme(*Frame, Text_PanelTitle, PDInventoryUI::GetTheme(this));
	PDInventoryUI::GetPresentation(this).ApplyAppearance(*this);
}

void UPDEquipmentPanelWidget::SetCellSize(const float CellSize)
{
	for (UPDEquipmentSlotWidget* SlotWidget : GetEquipmentSlots()) SlotWidget->SetCellSize(CellSize);
}

void UPDEquipmentPanelWidget::SetColumnCount(const int32 Columns)
{
	const TArray<UPDEquipmentSlotWidget*> Slots = {Slot_Headwear, Slot_UpperBody, Slot_Backpack, Slot_PrimaryWeapon, Slot_SecondaryWeapon};
	for (int32 I = 0; I < Slots.Num(); ++I)
		if (Slots[I])
			if (auto* GridSlot = Cast<UUniformGridSlot>(Slots[I]->Slot))
			{
				GridSlot->SetRow(I / FMath::Max(Columns, 1)); GridSlot->SetColumn(I % FMath::Max(Columns, 1));
			}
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

void UPDEquipmentPanelWidget::RefreshViewData(const TArray<FPDInventoryItemViewData>& Items)
{
	for (UPDEquipmentSlotWidget* SlotWidget : GetEquipmentSlots())
	{
		const auto* Item = Items.FindByPredicate([SlotWidget](const FPDInventoryItemViewData& Row) { return Row.SlotIndex == SlotWidget->GetEquipmentSlot(); });
		SlotWidget->SetItem(Item ? &Item->SourceItem : nullptr, Item && Item->bHeld);
	}
}

