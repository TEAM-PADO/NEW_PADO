#include "UI/NPC/Widget/PDNPCServiceItemWidget.h"

#include "CommonTextBlock.h"
#include "Components/TextBlock.h"
#include "Item/Definition/PDItemDefinition.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDItemTooltipWidget.h"

UPDNPCServiceItemWidget::UPDNPCServiceItemWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	InventoryPresentation = GetDefault<UPDInventoryUISettings>()->MainPresentation;
}

void UPDNPCServiceItemWidget::Configure(const UPDItemDefinition& Definition, FText Count, FText Status, bool bMissing, bool bInLocked)
{
	ItemId = Definition.ItemId;
	DisplayName = Definition.DisplayName;
	Icon = Definition.Icon;
	DisplayCount = MoveTemp(Count);
	StatusText = MoveTemp(Status);
	bShortage = bMissing;
	bServiceLocked = bInLocked;
	RefreshItem();
	if (const auto TooltipClass = PDInventoryUI::GetPresentation(this).TooltipClass.LoadSynchronous())
	{
		if (auto* Info = CreateWidget<UPDItemTooltipWidget>(this, TooltipClass))
		{
			FPDItemInstance Preview;
			Preview.ItemId = ItemId;
			Preview.Quantity = 1;
			Info->Configure(Preview, INDEX_NONE, false);
			SetToolTip(Info);
		}
	}
}

void UPDNPCServiceItemWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	RefreshItem();
}

void UPDNPCServiceItemWidget::RefreshItem()
{
	if (!ItemVisual || !ItemName || !ItemStatus || !ItemShortage || !ServiceLock) return;
	FPDItemInstance Preview;
	Preview.ItemId = ItemId;
	Preview.Quantity = 1;
	ItemVisual->SetupPreview(Preview, DisplayName, Icon, ItemSize);
	// Keep the inventory's category strip and put service quantities in its existing count label.
	if (auto* Count = Cast<UTextBlock>(ItemVisual->GetWidgetFromName(TEXT("Text_Count"))))
	{
		Count->SetText(DisplayCount);
		Count->SetVisibility(DisplayCount.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (UWidget* Name = ItemVisual->GetWidgetFromName(TEXT("Text_Label"))) Name->SetVisibility(ESlateVisibility::Collapsed);
	if (UWidget* Category = ItemVisual->GetWidgetFromName(TEXT("Text_Category"))) Category->SetVisibility(ESlateVisibility::Collapsed);
	ItemName->SetText(DisplayName);
	ItemStatus->SetText(StatusText);
	ItemShortage->SetText(StatusText);
	ItemStatus->SetVisibility(!bShortage && !StatusText.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	ItemShortage->SetVisibility(bShortage && !StatusText.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	ServiceLock->SetVisibility(bServiceLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	ItemVisual->SetSelected(GetSelected());
	ItemVisual->SetPreviewHovered(IsHovered());
}

void UPDNPCServiceItemWidget::NativeOnSelected(bool bBroadcast)
{
	Super::NativeOnSelected(bBroadcast);
	if (ItemVisual) ItemVisual->SetSelected(true);
}

void UPDNPCServiceItemWidget::NativeOnDeselected(bool bBroadcast)
{
	Super::NativeOnDeselected(bBroadcast);
	if (ItemVisual) ItemVisual->SetSelected(false);
}

void UPDNPCServiceItemWidget::NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event)
{
	Super::NativeOnMouseEnter(Geometry, Event);
	if (ItemVisual) ItemVisual->SetPreviewHovered(true);
}

void UPDNPCServiceItemWidget::NativeOnMouseLeave(const FPointerEvent& Event)
{
	Super::NativeOnMouseLeave(Event);
	if (ItemVisual) ItemVisual->SetPreviewHovered(false);
}
