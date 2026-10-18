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
	if (!WidgetTree->RootWidget)
	{
		auto* Size = WidgetTree->ConstructWidget<USizeBox>();
		TileSize = Size;
		Size->SetMinDesiredWidth(110);
		Size->SetMinDesiredHeight(132);
		WidgetTree->RootWidget = Size;
		auto* Border = WidgetTree->ConstructWidget<UBorder>();
		Border->SetBrushColor(UPDUITheme::Resolve(this)->Surface);
		Border->SetPadding(FMargin(bSale ? 6 : 10));
		Size->AddChild(Border);
		auto* Body = WidgetTree->ConstructWidget<UVerticalBox>();
		Border->AddChild(Body);
		IconSize = WidgetTree->ConstructWidget<USizeBox>();
		IconSize->SetHeightOverride(60);
		IconSize->SetWidthOverride(60);
		UVerticalBox* TextBody = Body;
		if (bSale)
		{
			auto* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
			Body->AddChildToVerticalBox(Row);
			Row->AddChildToHorizontalBox(IconSize)->SetPadding(FMargin(0, 0, 6, 0));
			TextBody = WidgetTree->ConstructWidget<UVerticalBox>();
			Row->AddChildToHorizontalBox(TextBody)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}
		else Body->AddChildToVerticalBox(IconSize)->SetHorizontalAlignment(HAlign_Center);
		ItemImage = WidgetTree->ConstructWidget<UImage>();
		IconSize->AddChild(ItemImage);
		ItemName = WidgetTree->ConstructWidget<UCommonTextBlock>();
		ItemName->SetAutoWrapText(!bSale);
		ItemName->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		TextBody->AddChildToVerticalBox(ItemName)->SetPadding(bSale ? FMargin(0, 0, 0, 2) : FMargin(0, 6, 0, 4));
		ItemPrice = WidgetTree->ConstructWidget<UCommonTextBlock>(UCommonTextBlock::StaticClass(), TEXT("Text_Sub_Price"));
		ItemPrice->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		TextBody->AddChildToVerticalBox(ItemPrice);
		auto* LineSize = WidgetTree->ConstructWidget<USizeBox>();
		LineSize->SetHeightOverride(3);
		Body->AddChildToVerticalBox(LineSize)->SetPadding(FMargin(0, bSale ? 3 : 6, 0, 0));
		SelectionLine = WidgetTree->ConstructWidget<UBorder>();
		LineSize->AddChild(SelectionLine);
	}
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
	TileSize->SetMinDesiredHeight(bSale ? 60 : 132);
	if (bSale) TileSize->SetHeightOverride(60);
	IconSize->SetHeightOverride(bSale ? 24 : 60);
	IconSize->SetWidthOverride(bSale ? 24 : 60);
	IconSize->SetVisibility(bEmptySlot ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	for (auto* Text : {ItemName.Get(), ItemPrice.Get()})
	{
		auto Font = Text->GetFont();
		Font.Size = FMath::Max(12, UPDUITheme::Resolve(this)->BodyFontSize - 4);
		Text->SetFont(Font);
	}
	auto PriceFont = ItemPrice->GetFont();
	PriceFont.Size = FMath::Max(12, UPDUITheme::Resolve(this)->BodyFontSize - 6);
	ItemPrice->SetFont(PriceFont);
	ItemPrice->SetVisibility(bEmptySlot ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	ItemName->SetJustification(bEmptySlot ? ETextJustify::Center : ETextJustify::Left);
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
	SelectionLine->SetBrushColor(GetSelected() ? UPDUITheme::Resolve(this)->Accent : FLinearColor::Transparent);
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
