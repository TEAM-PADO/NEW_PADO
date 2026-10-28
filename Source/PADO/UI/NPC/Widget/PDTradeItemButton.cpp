#include "UI/NPC/Widget/PDTradeItemButton.h"

#include "UI/NPC/PDTradeViewModel.h"
#include "UI/Common/PDUITheme.h"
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

TSharedRef<SWidget> UPDTradeItemButton::RebuildWidget()
{
	TileSize = Cast<USizeBox>(WidgetTree->RootWidget);
	RefreshEntry();
	return Super::RebuildWidget();
}

void UPDTradeItemButton::NativePreConstruct()
{
	Super::NativePreConstruct();
	RefreshEntry();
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

void UPDTradeItemButton::RefreshEntry()
{
	if (!ItemName || !ItemPrice || !ItemImage || !SelectionLine) return;
	IconSize->SetVisibility(bEmptySlot ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	ItemPrice->SetVisibility(bEmptySlot ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	SetToolTipText(bEmptySlot ? FText::GetEmpty() : Entry.DisplayName);
	ItemName->SetText(bEmptySlot ? UPDTradeViewModel::Text(TEXT("Sell.EmptySlot")) : Entry.DisplayName);
	// 가격을 모르는 미리보기(거래 연결 전)는 0 대신 수량만 보인다.
	ItemPrice->SetText(bEmptySlot ? FText::GetEmpty() : !bPriceKnown
		? FText::Format(UPDTradeViewModel::Text(TEXT("Item.QuantityFormat")), FText::AsNumber(DisplayQuantity))
		: FText::Format(UPDTradeViewModel::Text(bSale ? TEXT("Item.SaleFormat") : TEXT("Item.OfferFormat")),
			FText::AsNumber(Entry.UnitPrice), FText::AsNumber(DisplayQuantity)));
	if (auto* Texture = bEmptySlot ? nullptr : Entry.Icon.LoadSynchronous())
	{
		ItemImage->SetBrushFromTexture(Texture);
		ItemImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else ItemImage->SetVisibility(ESlateVisibility::Hidden);
	SelectionLine->SetVisibility(GetSelected() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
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
