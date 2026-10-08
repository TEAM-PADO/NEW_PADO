#include "UI/NPC/Widget/PDNPCTradeWidget.h"

#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/PDTradeDragDropOperation.h"
#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUISubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"

namespace
{
	FText TradeText(const TCHAR* Key) { return UPDTradeViewModel::Text(Key); }
	void FillTradeSlot(UHorizontalBoxSlot* Slot, float Weight, FMargin Padding = FMargin())
	{
		FSlateChildSize Size(ESlateSizeRule::Fill);
		Size.Value = Weight;
		Slot->SetSize(Size);
		Slot->SetPadding(Padding);
	}
}

UPDNPCTradeWidget::UPDNPCTradeWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bIsBackHandler = true;
	InputMode = EPDUIInputMode::Menu;
	ViewModelClass = UPDTradeViewModel::StaticClass();
}

UCommonTextBlock* UPDNPCTradeWidget::AddText(UVerticalBox* Parent, FText Label, bool bMuted, bool bTitle)
{
	const FName BaseName = bMuted ? FName(TEXT("Text_Sub")) : NAME_None;
	auto* Text = WidgetTree->ConstructWidget<UCommonTextBlock>(UCommonTextBlock::StaticClass(),
		MakeUniqueObjectName(WidgetTree, UCommonTextBlock::StaticClass(), BaseName));
	Text->SetText(Label);
	Text->SetAutoWrapText(true);
	const auto* Theme = UPDUITheme::Resolve(this);
	auto Font = Text->GetFont();
	const auto& Family = bTitle && Theme->TitleFont.FontObject ? Theme->TitleFont : Theme->BodyFont;
	if (Family.FontObject)
	{
		Font.FontObject = Family.FontObject;
		Font.TypefaceFontName = Family.TypefaceFontName;
	}
	Font.Size = bTitle ? Theme->TitleFontSize : Theme->BodyFontSize;
	Text->SetFont(Font);
	Text->SetColorAndOpacity(bMuted ? Theme->Muted : Theme->Foreground);
	Parent->AddChildToVerticalBox(Text)->SetPadding(FMargin(0, 0, 0, 6));
	return Text;
}

UPDButtonBase* UPDNPCTradeWidget::AddButton(UHorizontalBox* Parent, const TCHAR* Key, TFunction<void()> Action)
{
	if (!ButtonClass)
	{
		ButtonClass = LoadClass<UPDButtonBase>(nullptr, TEXT("/Game/PADO/UI/Common/WBP_PDButton.WBP_PDButton_C"));
	}
	if (!ButtonClass) return nullptr;
	auto* Button = CreateWidget<UPDButtonBase>(this, ButtonClass);
	Button->SetButtonText(TradeText(Key));
	Button->OnClicked().AddWeakLambda(this, [Action = MoveTemp(Action)] { Action(); });
	Parent->AddChildToHorizontalBox(Button)->SetPadding(FMargin(0, 0, 8, 0));
	return Button;
}

TSharedRef<SWidget> UPDNPCTradeWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		const auto* Theme = UPDUITheme::Resolve(this);
		auto* Root = WidgetTree->ConstructWidget<UOverlay>();
		WidgetTree->RootWidget = Root;
		auto* Dim = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_Dim"));
		Dim->SetColorAndOpacity(Theme->Dim);
		auto* DimSlot = Root->AddChildToOverlay(Dim);
		DimSlot->SetHorizontalAlignment(HAlign_Fill);
		DimSlot->SetVerticalAlignment(VAlign_Fill);
		auto* Scale = WidgetTree->ConstructWidget<UScaleBox>();
		Scale->SetStretch(EStretch::ScaleToFit);
		auto* ScaleSlot = Root->AddChildToOverlay(Scale);
		ScaleSlot->SetHorizontalAlignment(HAlign_Fill);
		ScaleSlot->SetVerticalAlignment(VAlign_Fill);
		auto* Size = WidgetTree->ConstructWidget<USizeBox>();
		Size->SetWidthOverride(WindowDimensions.X);
		Size->SetHeightOverride(WindowDimensions.Y);
		Scale->AddChild(Size);
		auto* Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_Window"));
		// Brush tint owns the theme color. BrushColor is a multiplier, not a second tint.
		FSlateBrush Background = Theme->PanelImage;
		if (!Background.GetResourceObject())
		{
			Background.DrawAs = ESlateBrushDrawType::Box;
			Background.TintColor = Theme->Panel;
		}
		Border->SetBrush(Background);
		Border->SetBrushColor(FLinearColor::White);
		Border->SetPadding(Theme->PanelPadding);
		Size->AddChild(Border);
		auto* Body = WidgetTree->ConstructWidget<UVerticalBox>();
		Border->AddChild(Body);
		auto* Header = WidgetTree->ConstructWidget<UHorizontalBox>();
		Body->AddChildToVerticalBox(Header)->SetPadding(FMargin(0, 0, 0, 16));
		auto* Identity = WidgetTree->ConstructWidget<UVerticalBox>();
		FillTradeSlot(Header->AddChildToHorizontalBox(Identity), .8f);
		ShopNameText = AddText(Identity, TradeText(TEXT("Title.Shop")), false, true);
		TradeTab = AddButton(Header, TEXT("Tab.Trade"), [this] { ShowTradeTab(); });
		QuestTab = AddButton(Header, TEXT("Tab.Quest"), [this] { ShowQuestTab(); });
		auto* Wallet = WidgetTree->ConstructWidget<UVerticalBox>();
		FillTradeSlot(Header->AddChildToHorizontalBox(Wallet), .8f, FMargin(24, 0));
		CreditsText = AddText(Wallet, TradeText(TEXT("Credits.Unknown")));
		CloseButton = AddButton(Header, TEXT("Button.Close"), [this] { CloseScreen(); });
		ServiceSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>();
		Body->AddChildToVerticalBox(ServiceSwitcher)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		auto* Columns = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TradeColumns"));
		ServiceSwitcher->AddChild(Columns);
		InventoryHost = WidgetTree->ConstructWidget<USizeBox>();
		FillTradeSlot(Columns->AddChildToHorizontalBox(InventoryHost), 1.f, FMargin(12, 0));
		InventoryFallback = WidgetTree->ConstructWidget<UVerticalBox>();
		InventoryHost->AddChild(InventoryFallback);
		auto* Detail = WidgetTree->ConstructWidget<UVerticalBox>();
		FillTradeSlot(Columns->AddChildToHorizontalBox(Detail), 1.f, FMargin(12, 0));
		auto* ModeTabs = WidgetTree->ConstructWidget<UHorizontalBox>();
		Detail->AddChildToVerticalBox(ModeTabs)->SetPadding(FMargin(0, 0, 0, 12));
		BuyTab = AddButton(ModeTabs, TEXT("Tab.Buy"), [this] { if (ViewModel) ViewModel->SetMode(EPDTradeMode::Buy); });
		SellTab = AddButton(ModeTabs, TEXT("Tab.Sell"), [this] { if (ViewModel) ViewModel->SetMode(EPDTradeMode::Sell); });
		auto* DetailTop = WidgetTree->ConstructWidget<UVerticalBox>();
		Detail->AddChildToVerticalBox(DetailTop)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		TradeSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>();
		DetailTop->AddChildToVerticalBox(TradeSwitcher);
		auto* IconSize = WidgetTree->ConstructWidget<USizeBox>();
		IconSize->SetHeightOverride(150);
		TradeSwitcher->AddChild(IconSize);
		SelectedImage = WidgetTree->ConstructWidget<UImage>();
		auto* IconScale = WidgetTree->ConstructWidget<UScaleBox>();
		IconScale->SetStretch(EStretch::ScaleToFit);
		IconSize->AddChild(IconScale);
		IconScale->AddChild(SelectedImage);
		SelectedImage->SetDesiredSizeOverride(FVector2D(140));
		SaleGrid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass(), TEXT("SaleSlots"));
		SaleGrid->SetSlotPadding(FMargin(4));
		TradeSwitcher->AddChild(SaleGrid);
		SelectedName = AddText(DetailTop, TradeText(TEXT("Item.Select")), false, true);
		// Only unusually long item descriptions scroll; slots and removal stay in view.
		auto* DescriptionSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ItemDescriptionHost"));
		DescriptionSize->SetHeightOverride(128);
		DetailTop->AddChildToVerticalBox(DescriptionSize)->SetPadding(FMargin(0, 0, 0, 6));
		auto* DescriptionScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ItemDescriptionScroll"));
		DescriptionSize->AddChild(DescriptionScroll);
		auto* DescriptionBox = WidgetTree->ConstructWidget<UVerticalBox>();
		DescriptionScroll->AddChild(DescriptionBox);
		SelectedDescription = AddText(DescriptionBox, TradeText(TEXT("Status.BackendPending")), true);
		auto* RemoveRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("SaleRemoveRow"));
		DetailTop->AddChildToVerticalBox(RemoveRow)->SetPadding(FMargin(0, 0, 0, 6));
		RemoveButton = AddButton(RemoveRow, TEXT("Sell.Remove"), [this]
		{
			if (ViewModel) ViewModel->RemoveSellItem(SelectedSaleId);
		});
		QuantityLabel = AddText(Detail, TradeText(TEXT("Quantity.Buy")), true);
		auto* QuantityRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TradeQuantityRow"));
		Detail->AddChildToVerticalBox(QuantityRow)->SetPadding(FMargin(0, 0, 0, 8));
		MinusButton = AddButton(QuantityRow, TEXT("Quantity.Minus"), [this] { ChangeQuantity(-1); });
		auto* QuantityBox = WidgetTree->ConstructWidget<UVerticalBox>();
		FillTradeSlot(QuantityRow->AddChildToHorizontalBox(QuantityBox), 1, FMargin(12, 0));
		QuantityText = AddText(QuantityBox, FText::AsNumber(1));
		PlusButton = AddButton(QuantityRow, TEXT("Quantity.Plus"), [this] { ChangeQuantity(1); });
		TotalText = AddText(Detail, TradeText(TEXT("Price.Unknown")));
		auto* Actions = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TradeActions"));
		Detail->AddChildToVerticalBox(Actions)->SetPadding(FMargin(0, 0, 0, 8));
		ConfirmButton = AddButton(Actions, TEXT("Button.BuyConfirm"), [this] { if (ViewModel) ViewModel->ConfirmTrade(); });
		ResetButton = AddButton(Actions, TEXT("Button.Reset"), [this] { if (ViewModel) ViewModel->ResetDraft(); });
		auto* Shop = WidgetTree->ConstructWidget<UVerticalBox>();
		FillTradeSlot(Columns->AddChildToHorizontalBox(Shop), 1.f, FMargin(12, 0));
		AddText(Shop, TradeText(TEXT("Shop.Items")));
		auto* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
		Shop->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		OfferGrid = WidgetTree->ConstructWidget<UUniformGridPanel>();
		OfferGrid->SetSlotPadding(FMargin(4));
		Scroll->AddChild(OfferGrid);
		QuestHost = WidgetTree->ConstructWidget<USizeBox>();
		ServiceSwitcher->AddChild(QuestHost);
		QuestFallback = WidgetTree->ConstructWidget<UVerticalBox>();
		QuestHost->AddChild(QuestFallback);
		AddText(QuestFallback, TradeText(TEXT("Tab.Quest")), false, true);
		AddText(QuestFallback, TradeText(TEXT("Quest.Pending")), true);
		StatusLabel = AddText(Body, FText::GetEmpty(), true);
		AddText(Body, TradeText(TEXT("Hint.Close")), true);
	}
	return Super::RebuildWidget();
}

TOptional<FUIInputConfig> UPDNPCTradeWidget::GetDesiredInputConfig() const
{
	FUIInputConfig Config(ECommonInputMode::Menu, EMouseCaptureMode::NoCapture);
	Config.bIgnoreMoveInput = true;
	Config.bIgnoreLookInput = true;
	return Config;
}

void UPDNPCTradeWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (auto* Player = GetOwningLocalPlayer())
	{
		if (auto* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			ViewModel = Cast<UPDTradeViewModel>(UI->FindOrCreateViewModel(ViewModelClass));
		}
	}
	if (ViewModel)
	{
		ViewModel->AddFieldValueChangedDelegate(UPDTradeViewModel::FFieldNotificationClassDescriptor::PresentationRevision,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleStateChanged));
	}
	RenderedSnapshotRevision = -1;
	if (InventoryWidget) InventoryHost->SetContent(InventoryWidget);
	if (QuestWidget) QuestHost->SetContent(QuestWidget);
	Render();
}

void UPDNPCTradeWidget::NativeDestruct()
{
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	Super::NativeDestruct();
}

void UPDNPCTradeWidget::HandleStateChanged(UObject*, UE::FieldNotification::FFieldId)
{
	Render();
}

void UPDNPCTradeWidget::SetInventoryWidget(UUserWidget* Widget)
{
	if (Widget && (Widget == this || Widget->GetOwningLocalPlayer() != GetOwningLocalPlayer())) return;
	InventoryWidget = Widget;
	if (InventoryHost) InventoryHost->SetContent(Widget ? static_cast<UWidget*>(Widget) : InventoryFallback.Get());
}

void UPDNPCTradeWidget::SetQuestWidget(UUserWidget* Widget)
{
	if (Widget && (Widget == this || Widget->GetOwningLocalPlayer() != GetOwningLocalPlayer())) return;
	QuestWidget = Widget;
	if (QuestHost) QuestHost->SetContent(Widget ? static_cast<UWidget*>(Widget) : QuestFallback.Get());
}

bool UPDNPCTradeWidget::RegisterSale(FName StackId, int32 Quantity)
{
	if (!ViewModel || ViewModel->bBusy) return false;
	SelectedSaleId = StackId;
	return ViewModel->AddSellItem(StackId, Quantity);
}

void UPDNPCTradeWidget::BuildInventoryFallback()
{
	if (!InventoryFallback || InventoryWidget) return;
	InventoryFallback->ClearChildren();
	AddText(InventoryFallback, TradeText(TEXT("Inventory.Title")));
	AddText(InventoryFallback, TradeText(TEXT("Inventory.Pending")), true);
	if (!ViewModel || !ViewModel->bSnapshotKnown) return;
	// Basic adapter-backed list until the dedicated inventory widget is supplied.
	AddText(InventoryFallback, TradeText(TEXT("Inventory.SellHint")), true);
	auto* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	InventoryFallback->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	auto* Grid = WidgetTree->ConstructWidget<UUniformGridPanel>();
	Grid->SetSlotPadding(FMargin(4));
	Scroll->AddChild(Grid);
	int32 Index = 0;
	for (const auto& Stack : ViewModel->Snapshot.SellableStacks)
	{
		auto* Tile = CreateWidget<UPDTradeItemButton>(this);
		Tile->SetEntry(Stack, Stack.AvailableQuantity, true);
		Tile->SetIsEnabled(!ViewModel->bBusy && ViewModel->Mode == EPDTradeMode::Sell && Stack.bCanTrade && Stack.AvailableQuantity > 0);
		Tile->OnClicked().AddWeakLambda(this, [this, Id = Stack.EntryId] { RegisterSale(Id); });
		Grid->AddChildToUniformGrid(Tile, Index / 2, Index % 2);
		++Index;
	}
}

void UPDNPCTradeWidget::BuildItemLists()
{
	if (!OfferGrid || !SaleGrid) return;
	if (!ViewModel || !ViewModel->bSnapshotKnown)
	{
		OfferGrid->ClearChildren();
		RenderedSnapshotRevision = -1;
		BuildInventoryFallback();
	}
	else if (RenderedSnapshotRevision != ViewModel->Snapshot.Revision || RenderedShopId != ViewModel->Snapshot.ShopId || RenderedMode != ViewModel->Mode)
	{
		OfferGrid->ClearChildren();
		int32 Index = 0;
		for (const auto& Offer : ViewModel->Snapshot.Offers)
		{
			auto* Tile = CreateWidget<UPDTradeItemButton>(this);
			Tile->SetEntry(Offer, Offer.AvailableQuantity);
			Tile->OnClicked().AddWeakLambda(this, [this, Id = Offer.EntryId] { if (ViewModel) ViewModel->SelectOffer(Id); });
			OfferGrid->AddChildToUniformGrid(Tile, Index / 3, Index % 3);
			++Index;
		}
		RenderedSnapshotRevision = ViewModel->Snapshot.Revision;
		RenderedShopId = ViewModel->Snapshot.ShopId;
		RenderedMode = ViewModel->Mode;
		BuildInventoryFallback();
	}
	for (int32 Index = 0; Index < OfferGrid->GetChildrenCount(); ++Index)
	{
		auto* Tile = Cast<UPDTradeItemButton>(OfferGrid->GetChildAt(Index));
		if (!Tile || !ViewModel || !ViewModel->Snapshot.Offers.IsValidIndex(Index)) continue;
		const auto& Offer = ViewModel->Snapshot.Offers[Index];
		Tile->SetIsSelected(Offer.EntryId == ViewModel->SelectedOfferId, false);
		Tile->SetIsEnabled(!ViewModel->bBusy && ViewModel->Mode == EPDTradeMode::Buy);
	}
	// Quantity/selection changes only rebuild the small sale grid, not the whole catalog.
	SaleGrid->ClearChildren();
	if (ViewModel && !ViewModel->SellLines.ContainsByPredicate([this](const auto& Line) { return Line.EntryId == SelectedSaleId; }))
	{
		SelectedSaleId = ViewModel->SellLines.IsEmpty() ? NAME_None : ViewModel->SellLines[0].EntryId;
	}
	for (int32 Index = 0; Index < UPDTradeViewModel::SellSlotCount; ++Index)
	{
		auto* Tile = CreateWidget<UPDTradeItemButton>(this);
		if (ViewModel && ViewModel->SellLines.IsValidIndex(Index))
		{
			const auto& Line = ViewModel->SellLines[Index];
			if (const auto* Stack = ViewModel->FindStack(Line.EntryId)) Tile->SetEntry(*Stack, Line.Quantity, true);
			Tile->SetIsSelected(Line.EntryId == SelectedSaleId, false);
			Tile->SetIsEnabled(!ViewModel->bBusy);
			Tile->OnClicked().AddWeakLambda(this, [this, Id = Line.EntryId] { SelectedSaleId = Id; Render(); });
		}
		else Tile->SetEmptySlot();
		SaleGrid->AddChildToUniformGrid(Tile, Index / 3, Index % 3);
	}
}

void UPDNPCTradeWidget::Render()
{
	if (!ServiceSwitcher || !TradeSwitcher) return;
	const bool bBusy = ViewModel && ViewModel->bBusy;
	const bool bSell = ViewModel && ViewModel->Mode == EPDTradeMode::Sell;
	BuildItemLists();
	ServiceSwitcher->SetActiveWidgetIndex(bQuestTab ? 1 : 0);
	TradeSwitcher->SetActiveWidgetIndex(bSell ? 1 : 0);
	UpdateTabSelection();
	const auto* Item = ViewModel ? (bSell ? ViewModel->FindStack(SelectedSaleId) : ViewModel->FindOffer(ViewModel->SelectedOfferId)) : nullptr;
	SelectedName->SetText(Item ? Item->DisplayName : TradeText(bSell ? TEXT("Sell.Title") : TEXT("Item.Select")));
	SelectedDescription->SetText(Item ? Item->Description : TradeText(bSell ? TEXT("Sell.Hint") : TEXT("Shop.Empty")));
	if (!bSell)
	{
		if (auto* Texture = Item ? Item->Icon.LoadSynchronous() : nullptr)
		{
			SelectedImage->SetBrushFromTexture(Texture);
			SelectedImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else SelectedImage->SetVisibility(ESlateVisibility::Hidden);
	}
	int32 Quantity = ViewModel ? ViewModel->BuyQuantity : 1;
	int32 MaxQuantity = ViewModel ? ViewModel->GetMaxBuyQuantity() : 0;
	if (bSell)
	{
		const auto* Line = ViewModel->SellLines.FindByPredicate([this](const auto& Entry) { return Entry.EntryId == SelectedSaleId; });
		Quantity = Line ? Line->Quantity : 0;
		MaxQuantity = Item ? Item->AvailableQuantity : 0;
	}
	QuantityLabel->SetText(TradeText(bSell ? TEXT("Quantity.Sell") : TEXT("Quantity.Buy")));
	QuantityText->SetText(FText::AsNumber(Quantity));
	int64 Total = 0;
	const bool bHasTotal = ViewModel && ViewModel->GetTotalPrice(Total);
	TotalText->SetText(bHasTotal ? FText::Format(TradeText(bSell ? TEXT("Price.Sell") : TEXT("Price.Buy")), FText::AsNumber(Total)) : TradeText(TEXT("Price.Unknown")));
	CreditsText->SetText(ViewModel && ViewModel->bSnapshotKnown ? FText::Format(TradeText(TEXT("Credits.Format")), FText::AsNumber(ViewModel->Snapshot.Credits)) : TradeText(TEXT("Credits.Unknown")));
	ShopNameText->SetText(ViewModel && ViewModel->bSnapshotKnown && !ViewModel->Snapshot.ShopName.IsEmpty() ? ViewModel->Snapshot.ShopName : TradeText(TEXT("Title.Shop")));
	const bool bBackendConnected = ViewModel && (ViewModel->OnNativeRequest.IsBound() || ViewModel->OnRequest.IsBound());
	StatusLabel->SetText(ViewModel && !ViewModel->StatusText.IsEmpty() ? ViewModel->StatusText :
		(ViewModel && ViewModel->bSnapshotKnown && bBackendConnected ? FText::GetEmpty() : TradeText(TEXT("Status.BackendPending"))));
	StatusLabel->SetVisibility(StatusLabel->GetText().IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (MinusButton) MinusButton->SetIsEnabled(!bBusy && Quantity > 1);
	if (PlusButton) PlusButton->SetIsEnabled(!bBusy && Quantity < MaxQuantity);
	if (RemoveButton)
	{
		RemoveButton->SetVisibility(bSell ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		RemoveButton->SetIsEnabled(!bBusy && !SelectedSaleId.IsNone());
	}
	if (ConfirmButton)
	{
		ConfirmButton->SetButtonText(TradeText(bSell ? TEXT("Button.SellConfirm") : TEXT("Button.BuyConfirm")));
		ConfirmButton->SetIsEnabled(ViewModel && ViewModel->CanConfirm());
		if (UPDUITheme::Resolve(this)->AccentButtonStyle) ConfirmButton->SetStyle(UPDUITheme::Resolve(this)->AccentButtonStyle);
	}
	if (ResetButton) ResetButton->SetIsEnabled(!bBusy);
	if (CloseButton) CloseButton->SetIsEnabled(!bBusy);
	if (TradeTab) TradeTab->SetIsEnabled(!bBusy);
	if (QuestTab) QuestTab->SetIsEnabled(!bBusy);
	if (BuyTab) BuyTab->SetIsEnabled(!bBusy);
	if (SellTab) SellTab->SetIsEnabled(!bBusy);
	// The temporary inventory list must also lock while a request is in flight.
	if (InventoryFallback) InventoryFallback->SetIsEnabled(!bBusy);
	OnPresentationChanged();
}

void UPDNPCTradeWidget::ChangeQuantity(int32 Delta)
{
	if (!ViewModel || ViewModel->bBusy) return;
	if (ViewModel->Mode == EPDTradeMode::Buy)
	{
		if (Delta > 0 && ViewModel->BuyQuantity >= ViewModel->GetMaxBuyQuantity()) return;
		ViewModel->SetBuyQuantity(ViewModel->BuyQuantity + Delta);
	}
	else if (const auto* Line = ViewModel->SellLines.FindByPredicate([this](const auto& Entry) { return Entry.EntryId == SelectedSaleId; }))
	{
		const auto* Stack = ViewModel->FindStack(SelectedSaleId);
		if (!Stack || (Delta > 0 && Line->Quantity >= Stack->AvailableQuantity)) return;
		ViewModel->SetSellQuantity(SelectedSaleId, Line->Quantity + Delta);
	}
}

void UPDNPCTradeWidget::UpdateTabSelection()
{
	for (auto* Button : {TradeTab.Get(), QuestTab.Get(), BuyTab.Get(), SellTab.Get()})
	{
		if (Button)
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
		}
	}
	if (TradeTab) TradeTab->SetIsSelected(!bQuestTab, false);
	if (QuestTab) QuestTab->SetIsSelected(bQuestTab, false);
	if (BuyTab) BuyTab->SetIsSelected(!ViewModel || ViewModel->Mode == EPDTradeMode::Buy, false);
	if (SellTab) SellTab->SetIsSelected(ViewModel && ViewModel->Mode == EPDTradeMode::Sell, false);
}

void UPDNPCTradeWidget::ShowTradeTab()
{
	if (ViewModel && ViewModel->bBusy) return;
	bQuestTab = false;
	Render();
}

void UPDNPCTradeWidget::ShowQuestTab()
{
	if (ViewModel && ViewModel->bBusy) return;
	bQuestTab = true;
	OnQuestTabRequested();
	Render();
}

bool UPDNPCTradeWidget::NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	const auto* TradeDrag = Cast<UPDTradeDragDropOperation>(Operation);
	if (!bQuestTab && ViewModel && ViewModel->Mode == EPDTradeMode::Sell && TradeDrag && SaleGrid &&
		SaleGrid->GetCachedGeometry().IsUnderLocation(Event.GetScreenSpacePosition()))
	{
		return RegisterSale(TradeDrag->StackId, TradeDrag->Quantity);
	}
	return Super::NativeOnDrop(Geometry, Event, Operation);
}

void UPDNPCTradeWidget::CloseScreen()
{
	if (ViewModel && ViewModel->bBusy) return;
	if (auto* Player = GetOwningLocalPlayer())
	{
		if (auto* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->RemoveWidget(this);
			return;
		}
	}
	DeactivateWidget();
}

bool UPDNPCTradeWidget::NativeOnHandleBackAction()
{
	CloseScreen();
	return true;
}

UWidget* UPDNPCTradeWidget::NativeGetDesiredFocusTarget() const
{
	return ConfirmButton && ConfirmButton->GetIsEnabled() ? static_cast<UWidget*>(ConfirmButton.Get()) : CloseButton.Get();
}
