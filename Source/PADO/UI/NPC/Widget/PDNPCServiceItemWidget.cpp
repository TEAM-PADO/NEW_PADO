#include "UI/NPC/Widget/PDNPCServiceItemWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "CommonTextBlock.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Item/Definition/PDItemDefinition.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDItemTooltipWidget.h"
#include "UI/Inventory/PDItemPresentationData.h"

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
	if (const auto TooltipClass = bShowItemTooltip ? PDInventoryUI::GetPresentation(this).TooltipClass.LoadSynchronous() : nullptr)
	{
		auto* Info = Cast<UPDItemTooltipWidget>(GetToolTip());
		if (!Info || Info->GetClass() != TooltipClass) Info = CreateWidget<UPDItemTooltipWidget>(this, TooltipClass);
		if (Info)
		{
			FPDItemInstance Preview;
			Preview.ItemId = ItemId;
			Preview.Quantity = 1;
			Info->Configure(Preview, INDEX_NONE, false);
			SetToolTip(Info);
		}
	}
	else SetToolTip(nullptr);
}

void UPDNPCServiceItemWidget::SetCraftMaterialShortage(const FText& Hint)
{
	if (!CraftMaterialShortageBadge && !Hint.IsEmpty())
	{
		auto* Canvas = ServiceLock ? Cast<UCanvasPanel>(ServiceLock->GetParent()) : nullptr;
		const auto* LockSlot = ServiceLock ? Cast<UCanvasPanelSlot>(ServiceLock->Slot) : nullptr;
		if (!Canvas || !LockSlot || !WidgetTree) return;

		constexpr float BadgeSize = 18.f;
		const FLinearColor BadgeColor = FLinearColor::FromSRGBColor(FColor(255, 112, 101));
		CraftMaterialShortageBadge = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CraftMaterialShortageBadge"));
		auto* BadgeSlot = Canvas->AddChildToCanvas(CraftMaterialShortageBadge);
		BadgeSlot->SetAnchors(LockSlot->GetAnchors());
		BadgeSlot->SetAlignment(LockSlot->GetAlignment());
		BadgeSlot->SetPosition(LockSlot->GetPosition());
		BadgeSlot->SetSize(FVector2D(BadgeSize, BadgeSize));
		BadgeSlot->SetZOrder(LockSlot->GetZOrder());

		auto* MaterialIcon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ShortageMaterialIcon"));
		MaterialIcon->SetBrushFromTexture(PDItemPresentation::ResolveCategoryIcon(this, nullptr));
		MaterialIcon->SetColorAndOpacity(BadgeColor);
		MaterialIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
		CraftMaterialShortageBadge->AddChildToCanvas(MaterialIcon)->SetSize(FVector2D(BadgeSize, BadgeSize));

		const FSlateColorBrush StrokeBrush(FLinearColor::White);
		auto* Slash = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ShortageSlash"));
		Slash->SetBrush(StrokeBrush);
		Slash->SetColorAndOpacity(BadgeColor);
		Slash->SetVisibility(ESlateVisibility::HitTestInvisible);
		Slash->SetRenderTransformAngle(-45.f);
		auto* SlashSlot = CraftMaterialShortageBadge->AddChildToCanvas(Slash);
		SlashSlot->SetAlignment(FVector2D(.5f, .5f));
		SlashSlot->SetPosition(FVector2D(BadgeSize * .5f, BadgeSize * .5f));
		SlashSlot->SetSize(FVector2D(BadgeSize + 2.f, 2.f));
		SlashSlot->SetZOrder(1);
	}
	if (CraftMaterialShortageBadge)
	{
		CraftMaterialShortageBadge->SetToolTipText(Hint);
		CraftMaterialShortageBadge->SetVisibility(Hint.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	}
}

void UPDNPCServiceItemWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	RefreshItem();
}

void UPDNPCServiceItemWidget::RefreshItem()
{
	// Keep the artist's preview image and sample labels while editing the card.
	if (IsDesignTime() && RecipeIcon) return;
	if ((!ItemVisual && !RecipeIcon) || !ItemName || !ItemStatus || !ItemShortage || !ServiceLock) return;
	FPDItemInstance Preview;
	Preview.ItemId = ItemId;
	Preview.Quantity = 1;
	if (ItemVisual) ItemVisual->SetupPreview(Preview, DisplayName, Icon, ItemSize);
	// Keep the inventory's category strip and put service quantities in its existing count label.
	if (auto* Count = ItemVisual ? Cast<UTextBlock>(ItemVisual->GetWidgetFromName(TEXT("Text_Count"))) : nullptr)
	{
		Count->SetText(DisplayCount);
		Count->SetVisibility(DisplayCount.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (UWidget* Name = ItemVisual ? ItemVisual->GetWidgetFromName(TEXT("Text_Label")) : nullptr) Name->SetVisibility(ESlateVisibility::Collapsed);
	if (UWidget* Category = ItemVisual ? ItemVisual->GetWidgetFromName(TEXT("Text_Category")) : nullptr) Category->SetVisibility(ESlateVisibility::Collapsed);
	if (RecipeIcon) PDItemPresentation::SetItemIcon(*RecipeIcon, PDItemPresentation::ResolveItemIcon(PDInventoryUI::FindDefinition(this, Preview)));
	if (RecipeCount)
	{
		RecipeCount->SetText(DisplayCount.IsEmpty() ? FText::GetEmpty() :
			FText::Format(NSLOCTEXT("PADO.NPC", "RecipeYield", "×{0}"), DisplayCount));
		RecipeCount->SetVisibility(DisplayCount.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (RecipeCategoryIcon)
	{
		UTexture2D* Category = PDItemPresentation::ResolveCategoryIcon(this, PDInventoryUI::FindDefinition(this, Preview));
		RecipeCategoryIcon->SetBrushFromTexture(Category);
		RecipeCategoryIcon->SetVisibility(Category ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	ItemName->SetText(DisplayName);
	ItemStatus->SetText(StatusText);
	ItemShortage->SetText(StatusText);
	ItemStatus->SetVisibility(!bShortage && !StatusText.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	ItemShortage->SetVisibility(bShortage && !StatusText.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	ServiceLock->SetVisibility(bServiceLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (ItemVisual) { ItemVisual->SetSelected(GetSelected()); ItemVisual->SetPreviewHovered(IsHovered() || HasAnyUserFocus()); }
	NativeOnCurrentTextStyleChanged();
}

void UPDNPCServiceItemWidget::NativeOnCurrentTextStyleChanged()
{
	Super::NativeOnCurrentTextStyleChanged();
	if (!RecipeIcon) return;
	if (const auto* TextStyle = GetCurrentTextStyle())
	{
		if (RecipeCount) RecipeCount->SetColorAndOpacity(FSlateColor(TextStyle->Color));
		if (RecipeCategoryIcon) RecipeCategoryIcon->SetColorAndOpacity(TextStyle->Color);
	}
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
	if (ItemVisual) ItemVisual->SetPreviewHovered(HasAnyUserFocus());
}

void UPDNPCServiceItemWidget::NativeOnAddedToFocusPath(const FFocusEvent& Event)
{
	Super::NativeOnAddedToFocusPath(Event);
	if (ItemVisual) ItemVisual->SetPreviewHovered(true);
}

void UPDNPCServiceItemWidget::NativeOnRemovedFromFocusPath(const FFocusEvent& Event)
{
	Super::NativeOnRemovedFromFocusPath(Event);
	if (ItemVisual) ItemVisual->SetPreviewHovered(IsHovered());
}
