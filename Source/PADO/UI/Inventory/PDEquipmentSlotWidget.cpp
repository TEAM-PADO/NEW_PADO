// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDEquipmentSlotWidget.h"
#include "PADO/Inventory/PDInventoryComponent.h"

#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "UI/Inventory/PDInventoryDragDropOperation.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDEquipmentSlotWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetItem(nullptr, false);
}

void UPDEquipmentSlotWidget::NativePreConstruct()
{
	// 테마가 이름표를 기본 색으로 칠하므로 손에 든 칸 강조를 다시 얹는다.
	Super::NativePreConstruct();
	RefreshLabelColor();
}

void UPDEquipmentSlotWidget::SetScreen(UPDInventoryScreenWidget* InScreen)
{
	Screen = InScreen;
}

void UPDEquipmentSlotWidget::Configure(const int32 InEquipmentSlot, const FText& InSlotName)
{
	EquipmentSlot = InEquipmentSlot;
	SlotName = InSlotName;
	RefreshLabel();
}

void UPDEquipmentSlotWidget::SetItem(const FPDItemInstance* InItem, const bool bInHeld)
{
	bHasItem = InItem != nullptr;
	Item = bHasItem ? *InItem : FPDItemInstance();
	bHeld = bHasItem && bInHeld;

	const UPDItemDefinition* Definition = bHasItem ? PDInventoryUI::FindDefinition(this, Item) : nullptr;
	if (UTexture2D* Icon = Definition ? Definition->Icon.Get() : nullptr)
	{
		Image_Icon->SetBrushFromTexture(Icon);
		Image_Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else
	{
		Image_Icon->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (Text_ItemName)
	{
		FText ItemText;
		if (bHasItem)
		{
			const FText CornerText = PDInventoryUI::GetCornerText(Definition, Item);
			ItemText = CornerText.IsEmpty()
				? PDInventoryUI::GetDisplayName(Definition, Item)
				: FText::Format(PDInventoryUI::GetText(TEXT("Equipment.ItemFormat")), PDInventoryUI::GetDisplayName(Definition, Item), CornerText);
		}
		Text_ItemName->SetText(ItemText);
	}

	if (Panel_Occupied)
	{
		Panel_Occupied->SetVisibility(bHasItem ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}

	RefreshLabelColor();
	RefreshLabel();
}

void UPDEquipmentSlotWidget::RefreshLabelColor()
{
	if (Border_Label)
	{
		const UPDUITheme& Theme = PDInventoryUI::GetTheme(this);
		Border_Label->SetBrushColor(bHeld ? Theme.Accent : PDInventoryUI::GetHeaderColor(Theme));
	}
}

void UPDEquipmentSlotWidget::RefreshLabel()
{
	// 패널이 이 칸보다 먼저 초기화되면 Configure 시점에는 아직 위젯이 묶이지 않았다.
	// 그때는 이 칸의 NativeOnInitialized가 다시 부른다.
	if (!Text_SlotName)
	{
		return;
	}

	Text_SlotName->SetText(bHeld ? FText::Format(PDInventoryUI::GetText(TEXT("Equipment.HeldFormat")), SlotName) : SlotName);
}

void UPDEquipmentSlotWidget::RestoreSlotColor()
{
	Border_Slot->SetBrushColor(PDInventoryUI::GetBodyColor(PDInventoryUI::GetTheme(this)));
}

FReply UPDEquipmentSlotWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (!OwnerScreen || !bHasItem)
	{
		return FReply::Unhandled();
	}

	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		OwnerScreen->HideItemMenu();
		return FReply::Handled().DetectDrag(TakeWidget(), EKeys::LeftMouseButton);
	}

	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		OwnerScreen->ShowItemMenu(Item, EquipmentSlot, true, InMouseEvent.GetScreenSpacePosition());
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

FReply UPDEquipmentSlotWidget::NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 두 번 누르면 그 칸의 무기를 손에 든다. 1·2번 키와 같다.
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (OwnerScreen && UPDInventoryComponent::IsWeaponSlot(EquipmentSlot) && bHasItem && !bHeld && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		OwnerScreen->RequestHold(EquipmentSlot);
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

void UPDEquipmentSlotWidget::NativeOnDragDetected(
	const FGeometry& InGeometry,
	const FPointerEvent& InMouseEvent,
	UDragDropOperation*& OutOperation)
{
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	OutOperation = OwnerScreen && bHasItem ? OwnerScreen->BeginDrag(Item, EquipmentSlot, true) : nullptr;
}

void UPDEquipmentSlotWidget::NativeOnDragEnter(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	Super::NativeOnDragEnter(InGeometry, InDragDropEvent, InOperation);

	const UPDInventoryDragDropOperation* Operation = Cast<UPDInventoryDragDropOperation>(InOperation);
	const UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (Operation && OwnerScreen)
	{
		Border_Slot->SetBrushColor(PDInventoryUI::GetDropColor(PDInventoryUI::GetTheme(this), OwnerScreen->CanDropOnEquipmentSlot(*Operation, EquipmentSlot)));
	}
}

void UPDEquipmentSlotWidget::NativeOnDragLeave(const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation)
{
	Super::NativeOnDragLeave(InDragDropEvent, InOperation);
	RestoreSlotColor();
}

bool UPDEquipmentSlotWidget::NativeOnDrop(
	const FGeometry& InGeometry,
	const FDragDropEvent& InDragDropEvent,
	UDragDropOperation* InOperation)
{
	RestoreSlotColor();

	UPDInventoryDragDropOperation* Operation = Cast<UPDInventoryDragDropOperation>(InOperation);
	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (!Operation || !OwnerScreen)
	{
		return false;
	}

	Operation->bDroppedInsideScreen = true;
	return OwnerScreen->DropOnEquipmentSlot(*Operation, EquipmentSlot);
}

void UPDEquipmentSlotWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);

	UPDInventoryScreenWidget* OwnerScreen = Screen.Get();
	if (OwnerScreen && bHasItem)
	{
		OwnerScreen->ShowTooltip(Item);
	}
}

void UPDEquipmentSlotWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);

	if (UPDInventoryScreenWidget* OwnerScreen = Screen.Get())
	{
		OwnerScreen->HideTooltip();
	}
}

