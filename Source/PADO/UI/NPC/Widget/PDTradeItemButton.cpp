#include "UI/NPC/Widget/PDTradeItemButton.h"

#include "UI/NPC/PDTradeViewModel.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDItemTooltipWidget.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDItemPresentationData.h"

UPDTradeItemButton::UPDTradeItemButton(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	InventoryPresentation = GetDefault<UPDInventoryUISettings>()->TradePresentation;
}

TSharedRef<SWidget> UPDTradeItemButton::RebuildWidget()
{
	TileSize = Cast<USizeBox>(WidgetTree->RootWidget);
	RefreshEntry();
	return Super::RebuildWidget();
}

void UPDTradeItemButton::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (IsDesignTime() || bMinimalOffer) OfferAppearance.Apply(*this);
	RefreshEntry();
	if (const auto TooltipClass = PDInventoryUI::GetPresentation(this).TooltipClass.LoadSynchronous())
	{
		if (auto* Info = CreateWidget<UPDItemTooltipWidget>(this, TooltipClass))
		{
			FPDItemInstance Instance = Entry.Item;
			if (!Instance.ItemId.IsValid()) Instance = FPDItemInstance::MakeNew(FGameplayTag::RequestGameplayTag(Entry.ItemId, false), 1);
			Info->Configure(Instance, INDEX_NONE, false);
			SetToolTip(Info);
		}
	}
}

void UPDTradeItemButton::SetEntry(const FPDTradeItem& Item, int32 Quantity, bool bSaleSlot, bool bInPriceKnown)
{
	Entry = Item;
	DisplayQuantity = Quantity;
	bSale = bSaleSlot;
	bPriceKnown = bInPriceKnown;
	bEmptySlot = false;
	SetIsSelectable(true);
	SetIsToggleable(true);
	RefreshEntry();
	if (auto* Info = Cast<UPDItemTooltipWidget>(GetToolTip()))
	{
		FPDItemInstance Instance = Entry.Item;
		if (!Instance.ItemId.IsValid()) Instance.ItemId = FGameplayTag::RequestGameplayTag(Entry.ItemId, false);
		Info->Configure(Instance, INDEX_NONE, false);
	}
}

void UPDTradeItemButton::SetEmptySlot()
{
	bEmptySlot = true;
	bSale = true;
	SetIsSelectable(false);
	SetIsEnabled(true);
	SetIsInteractionEnabled(false);
	RefreshEntry();
}

void UPDTradeItemButton::SetCatalogOffer(const FPDTradeItem& Offer)
{
	if (bMinimalOffer && FPDTradeItem::StaticStruct()->CompareScriptStruct(&Entry, &Offer, PPF_None)) return;
	if (!bMinimalOffer)
	{
		bMinimalOffer = true;
		OfferAppearance.Apply(*this);
	}
	SetEntry(Offer, Offer.AvailableQuantity);
}

void UPDTradeItemButton::RefreshEntry()
{
	if (!ItemName || !ItemPrice || !ItemImage || !SelectionLine) return;
	if (auto* SelectedFill = GetWidgetFromName(TEXT("CatalogSelectedFill")))
		SelectedFill->SetVisibility(GetSelected() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (!bUseAuthoredInteractionFx && GetWidgetFromName(TEXT("FX_Interaction"))) CatalogAccent.SetTarget(*this, GetSelected(), false);
	UWidget* Lock = GetWidgetFromName(TEXT("LockBadge"));
	const bool bOfferLocked = !bEmptySlot && Entry.bLocked;
	const bool bStationCatalogTile = bMinimalOffer && Lock != nullptr;
	const bool bInsufficientCredits = bStationCatalogTile && bPriceKnown && Entry.bCanTrade && !bOfferLocked && !Entry.bAffordable;
	if (Lock) Lock->SetVisibility(bOfferLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (bStationCatalogTile)
	{
		const auto& Theme = *UPDUITheme::Resolve(this);
		const auto TextRole = bOfferLocked ? EPDUIChromeColor::SecondaryText : EPDUIChromeColor::Text;
		const FLinearColor Ink = bInsufficientCredits ? Theme.Negative
			: FPDUIChromeBindings::ResolveColor(TextRole,
				ItemPrice->GetColorAndOpacity().GetSpecifiedColor(), this);
		ItemPrice->SetColorAndOpacity(FSlateColor(Ink));
	}
	else if (const auto* Ink = Cast<UCommonTextBlock>(GetWidgetFromName(Entry.bAffordable ? TEXT("PriceNormalStyle") : TEXT("PriceInsufficientStyle"))))
		ItemPrice->SetColorAndOpacity(Ink->GetColorAndOpacity());
	if (!AuthoredIconOpacity.IsSet()) AuthoredIconOpacity=ItemImage->GetRenderOpacity();
	ItemImage->SetRenderOpacity(AuthoredIconOpacity.GetValue() * (bOfferLocked ? LockedIconOpacity : 1.f));
	if (ItemVisual) ItemVisual->SetRenderOpacity(Entry.bLocked ? .42f : 1.f);
	FPDItemInstance IconItem = Entry.Item;
	if (!IconItem.ItemId.IsValid()) IconItem.ItemId = FGameplayTag::RequestGameplayTag(Entry.ItemId, false);
	const auto* IconDefinition = PDInventoryUI::FindDefinition(this, IconItem);
	UTexture2D* Texture = bEmptySlot ? nullptr : IconDefinition ? PDItemPresentation::ResolveItemIcon(IconDefinition) : Entry.Icon.LoadSynchronous();
	IconSize->SetVisibility(Texture || bMinimalOffer ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	ItemPrice->SetVisibility(bEmptySlot ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (bEmptySlot) SetToolTip(nullptr);
	ItemName->SetText(bEmptySlot ? UPDTradeViewModel::Text(TEXT("Sell.EmptySlot")) : Entry.DisplayName);
	ItemName->SetVisibility(bMinimalOffer ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (ItemFallbackName)
	{
		ItemFallbackName->SetText(Entry.DisplayName);
		ItemFallbackName->SetVisibility(bMinimalOffer && !Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	// 가격을 모르는 미리보기(거래 연결 전)는 0 대신 수량만 보인다.
	ItemPrice->SetText(bEmptySlot ? FText::GetEmpty() : !bPriceKnown
		? FText::Format(UPDTradeViewModel::Text(TEXT("Item.QuantityFormat")), FText::AsNumber(DisplayQuantity))
		: bMinimalOffer ? FText::Format(bInsufficientCredits ? NSLOCTEXT("PADO.NPC", "OfferPriceInsufficient", "◇ {0} !")
			: NSLOCTEXT("PADO.NPC", "OfferPriceOnly", "◇ {0}"), FText::AsNumber(Entry.UnitPrice))
		: FText::Format(UPDTradeViewModel::Text(bSale ? TEXT("Item.SaleFormat") : TEXT("Item.OfferFormat")),
			FText::AsNumber(Entry.UnitPrice), FText::AsNumber(DisplayQuantity)));
	if (Texture)
	{
		PDItemPresentation::SetItemIcon(*ItemImage, Texture);
		ItemImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else ItemImage->SetVisibility(ESlateVisibility::Hidden);
	if (auto* Category = Cast<UImage>(GetWidgetFromName(TEXT("CatalogCategoryIcon"))))
	{
		FPDItemInstance Instance = Entry.Item;
		if (!Instance.ItemId.IsValid()) Instance.ItemId = FGameplayTag::RequestGameplayTag(Entry.ItemId, false);
		const auto* Definition = PDInventoryUI::FindDefinition(this, Instance);
		auto* CategoryTexture = bEmptySlot ? nullptr : PDItemPresentation::ResolveCategoryIcon(this, Definition);
		if (CategoryTexture) Category->SetBrushFromTexture(CategoryTexture);
		Category->SetVisibility(CategoryTexture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	SelectionLine->SetVisibility(GetSelected() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	if (ItemVisual)
	{
		FPDItemInstance Instance = Entry.Item;
		if (!Instance.ItemId.IsValid()) Instance.ItemId = FGameplayTag::RequestGameplayTag(Entry.ItemId, false);
		ItemVisual->SetupPreview(Instance, ItemName->GetText(), Texture,
			PDInventoryUI::GetSlotPaintSize(PDInventoryUI::GetPresentation(this).CellSize, this));
		ItemVisual->SetSelected(GetSelected());
		ItemVisual->SetPreviewHovered(IsHovered());
		IconSize->SetVisibility(ESlateVisibility::HitTestInvisible);
		ItemName->SetVisibility(ESlateVisibility::Collapsed);
		if (ItemFallbackName) ItemFallbackName->SetVisibility(ESlateVisibility::Collapsed);
		SelectionLine->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UPDTradeItemButton::NativeOnSelected(bool bBroadcast)
{
	Super::NativeOnSelected(bBroadcast);
	RefreshEntry();
}

void UPDTradeItemButton::NativeOnDeselected(bool bBroadcast)
{
	Super::NativeOnDeselected(bBroadcast);
	RefreshEntry();
}

void UPDTradeItemButton::NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event)
{
	Super::NativeOnMouseEnter(Geometry, Event);
	if (ItemVisual) ItemVisual->SetPreviewHovered(true);
}

void UPDTradeItemButton::NativeOnMouseLeave(const FPointerEvent& Event)
{
	Super::NativeOnMouseLeave(Event);
	if (ItemVisual) ItemVisual->SetPreviewHovered(false);
}

void UPDTradeItemButton::NativeDestruct()
{
	CatalogAccent.Reset(*this);
	Super::NativeDestruct();
}
