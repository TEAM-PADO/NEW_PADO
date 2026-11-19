#include "UI/NPC/Widget/PDNPCTradePage.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"

#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/NPC/PDTradeDragDropOperation.h"
#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "UI/NPC/Widget/PDTradeInventoryPanel.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDQuantityRules.h"
#include "UI/Common/PDUITheme.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/Texture2D.h"

namespace PDNPCTrade
{
	/** 판매 칸에 그린 내용(칸·묶음·수량)이 같은지다. 같으면 타일을 다시 만들지 않는다. */
	bool SameEntries(const TArray<FPDItemContainerEntry>& A, const TArray<FPDItemContainerEntry>& B)
	{
		if (A.Num() != B.Num()) return false;
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			if (A[Index].SlotIndex != B[Index].SlotIndex || A[Index].Item.InstanceId != B[Index].Item.InstanceId ||
				A[Index].Item.ItemId != B[Index].Item.ItemId || A[Index].Item.Quantity != B[Index].Item.Quantity)
			{
				return false;
			}
		}
		return true;
	}
}

namespace
{
	FText TradeText(const TCHAR* Key) { return UPDTradeViewModel::Text(Key); }

	/** 구매 목록 탭 순서다(UI 문서 §5). */
	const EPDShopTab ShopTabs[] = {EPDShopTab::Other, EPDShopTab::Weapon, EPDShopTab::Ammo, EPDShopTab::Gear, EPDShopTab::Consumable};

	FName ShopFilterName(const EPDShopTab Tab)
	{
		const FString Suffix = Tab == EPDShopTab::Other ? TEXT("All") : StaticEnum<EPDShopTab>()->GetNameStringByValue(static_cast<int64>(Tab));
		return FName(*(TEXT("ShopFilter_") + Suffix));
	}

	const TCHAR* ShopTabKey(const EPDShopTab Tab)
	{
		switch (Tab)
		{
		case EPDShopTab::Ammo: return TEXT("Shop.Tab.Ammo");
		case EPDShopTab::Gear: return TEXT("Shop.Tab.Gear");
		case EPDShopTab::Consumable: return TEXT("Shop.Tab.Consumable");
		default: return TEXT("Shop.Tab.Weapon");
		}
	}
}

UPDNPCTradeWidget& UPDNPCTradePage::Screen() const
{
	return *CastChecked<UPDNPCTradeWidget>(GetOuter());
}

void UPDNPCTradePage::OnConstruct()
{
	RenderedSnapshotRevision = -1;
	if (InventoryHost && InventoryWidget) InventoryHost->SetContent(InventoryWidget);
}

void UPDNPCTradePage::ResetPreview()
{
	bShowInventoryInBuy = false;
	PreviewOfferId = NAME_None;
	PreviewOfferTile.Reset();
	bOfferPinned = false;
}

UWidget* UPDNPCTradePage::GetFocusTarget() const
{
	const UPDTradeViewModel* Model = Screen().ViewModel;
	return ConfirmButton && Model && Model->CanConfirm() ? ConfirmButton.Get() : nullptr;
}

bool UPDNPCTradePage::BindLayout(bool bBind)
{
#define NPC_BIND(Type, Field, Name) Field = Cast<Type>(PDNPCDesigner::FindWidget(&Screen(), TEXT(Name)))
	NPC_BIND(USizeBox, InventoryHost, "InventoryHost");
	NPC_BIND(UVerticalBox, InventoryFallback, "InventoryFallback");
	NPC_BIND(UUniformGridPanel, InventoryGrid, "InventoryGrid");
	NPC_BIND(UVerticalBox, DetailColumn, "TradeDetail");
	NPC_BIND(UWidgetSwitcher, TradeSwitcher, "TradeSwitcher");
	NPC_BIND(UUniformGridPanel, OfferGrid, "OfferGrid");
	NPC_BIND(UHorizontalBox, ShopTabRow, "ShopTabs");
	NPC_BIND(UCommonTextBlock, ShopEmptyText, "ShopEmptyText");
	NPC_BIND(USizeBox, SaleHost, "SaleSlotsHost");
#define NPC_SELF(Type, Field) NPC_BIND(Type, Field, #Field)
	NPC_SELF(UCommonTextBlock, SelectedName); NPC_SELF(UCommonTextBlock, SelectedDescription);
	NPC_SELF(UCommonTextBlock, QuantityText); NPC_SELF(UCommonTextBlock, QuantityLabel);
	NPC_SELF(UCommonTextBlock, TotalText);
	NPC_SELF(UImage, SelectedImage);
	NPC_SELF(UPDButtonBase, BuyTab); NPC_SELF(UPDButtonBase, SellTab);
	NPC_SELF(UPDButtonBase, MinusButton); NPC_SELF(UPDButtonBase, PlusButton);
	if (ConfirmButton)
	{
		UpdatePurchaseButtonStyle(true);
	}
	NPC_SELF(UPDButtonBase, ConfirmButton); NPC_SELF(UPDButtonBase, ResetButton);
#undef NPC_SELF
#undef NPC_BIND
	if (!ensureMsgf(TradeSwitcher && InventoryHost && SelectedName, TEXT("NPC layout is missing required trade controls."))) return false;
	ApplyTradeTheme();
	if (bBind)
	{
		ShopTabButtons.Reset();
		for (const EPDShopTab Tab : ShopTabs)
		{
			auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(&Screen(), ShopFilterName(Tab)));
			if (Button) Button->OnClicked().AddWeakLambda(this, [this, Tab] { ShowShopTab(Tab); });
			ShopTabButtons.Add(Button);
		}
		BuyTab->OnClicked().AddWeakLambda(this, [this] { DismissOfferPreview(); bShowInventoryInBuy = false; if (Screen().ViewModel) Screen().ViewModel->SetMode(EPDTradeMode::Buy); });
		SellTab->OnClicked().AddWeakLambda(this, [this] { DismissOfferPreview(); if (Screen().ViewModel) Screen().ViewModel->SetMode(EPDTradeMode::Sell); });
		if (auto* Toggle = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeInventoryToggle"))))
			Toggle->OnClicked().AddWeakLambda(this, [this] { if (Screen().IsBusy()) return; DismissOfferPreview(); bShowInventoryInBuy = !bShowInventoryInBuy; Screen().Render(); });
		for (const auto& Action : {TPair<const TCHAR*, int32>(TEXT("ContextMinus"), -1), TPair<const TCHAR*, int32>(TEXT("ContextPlus"), 1)})
			if (auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(&Screen(), FName(Action.Key))))
				Button->OnClicked().AddWeakLambda(this, [this, Delta = Action.Value] { if (bOfferPinned) ChangeQuantity(Delta); });
		if (auto* Max = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(&Screen(), TEXT("ContextMax"))))
			Max->OnClicked().AddWeakLambda(this, [this] { if (bOfferPinned && Screen().ViewModel && !Screen().IsBusy()) Screen().ViewModel->SetBuyQuantity(Screen().ViewModel->GetMaxBuyQuantity()); });
		if (auto* Confirm = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(&Screen(), TEXT("ContextConfirm"))))
			Confirm->OnClicked().AddWeakLambda(this, [this] { if (bOfferPinned && IsMinimalBuyShown() && Screen().ViewModel) Screen().ViewModel->ConfirmTrade(); });
		MinusButton->OnClicked().AddWeakLambda(this, [this] { ChangeQuantity(-1); });
		PlusButton->OnClicked().AddWeakLambda(this, [this] { ChangeQuantity(1); });
		ConfirmButton->OnClicked().AddWeakLambda(this, [this] { if (Screen().ViewModel) Screen().ViewModel->ConfirmTrade(); });
		ResetButton->OnClicked().AddWeakLambda(this, [this] { if (Screen().ViewModel) Screen().ViewModel->ResetDraft(); });
		if (const auto GridClass = PDInventoryUI::GetPresentation(&Screen()).GridClass.LoadSynchronous())
		{
			SaleGrid = CreateWidget<UPDInventorySlotGridWidget>(&Screen(), GridClass);
			SaleGrid->SetExternalItemHandlers(FPDItemTileDrag::CreateUObject(this, &ThisClass::MakeSaleDrag),
				FPDItemTileAction::CreateUObject(this, &ThisClass::HandleSaleDoubleClick), FPDItemTileAction::CreateUObject(this, &ThisClass::HandleSaleClick));
			Cast<UScrollBox>(SaleHost->GetContent())->AddChild(SaleGrid);
		}
	}
	return true;
}

void UPDNPCTradePage::ApplyTradeTheme()
{
	const FPDNPCTradeTheme& Theme = UPDUITheme::Get()->NPCTrade;
	PurchaseButtonStyle = nullptr;
	if (!Theme.bEnabled) return;

	const UUserWidget* Layout = PDNPCDesigner::GetLayout(&Screen());
	if (!Layout) return;
	const bool bStationCatalog = Layout->GetWidgetFromName(TEXT("StationCatalogLayout")) != nullptr;
	PurchaseButtonStyle = bStationCatalog ? Theme.StationPurchaseButtonStyle : Theme.PurchaseButtonStyle;
	UpdatePurchaseButtonStyle(Screen().ViewModel && Screen().ViewModel->Mode == EPDTradeMode::Sell);
	if (PurchaseButtonStyle)
	{
		if (auto* ContextConfirm = Cast<UPDButtonBase>(Layout->GetWidgetFromName(TEXT("ContextConfirm"))))
			ContextConfirm->SetPresentationStyle(PurchaseButtonStyle);
	}

	const auto TintBorder = [Layout](const FName Name, const FLinearColor& Fill, const FLinearColor& Line)
	{
		if (auto* Border = Cast<UBorder>(Layout->GetWidgetFromName(Name)))
		{
			FSlateBrush Brush = Border->Background;
			Brush.TintColor = Fill.CopyWithNewOpacity(Brush.TintColor.GetSpecifiedColor().A);
			Brush.OutlineSettings.Color = Line.CopyWithNewOpacity(Brush.OutlineSettings.Color.GetSpecifiedColor().A);
			Border->SetBrush(Brush);
		}
	};
	TintBorder(TEXT("TradeDetailsPanel"), Theme.DetailBackground, Theme.DetailLine);
	TintBorder(TEXT("TradePopoverFrame"), Theme.DetailBackground, Theme.DetailLine);
	TintBorder(TEXT("StationTransactionWell"), Theme.DetailBackground, Theme.DetailLine);
	TintBorder(TEXT("TradeCategoryChip"), Theme.DetailBackground, Theme.DetailLine);
	TintBorder(TEXT("TradeDescriptionRule"), Theme.DetailLine, Theme.DetailLine);
	TintBorder(TEXT("TradeTransactionRule"), Theme.DetailLine, Theme.DetailLine);

	const auto TintLabels = [Layout](std::initializer_list<const TCHAR*> Names, const FLinearColor& Color)
	{
		for (const TCHAR* Name : Names)
			if (auto* Label = Cast<UCommonTextBlock>(Layout->GetWidgetFromName(FName(Name))))
				Label->SetColorAndOpacity(FSlateColor(Color));
	};
	// Only neutral labels use these colors. Affordability, item grades and status bands own their colors.
	TintLabels({TEXT("SelectedName"), TEXT("TradeAttributes"), TEXT("TradeHealValue"), TEXT("TradeUseTimeValue"),
		TEXT("TotalText"), TEXT("QuantityText"), TEXT("ContextName"), TEXT("ContextPrice"), TEXT("ContextTotal"),
		TEXT("ContextQuantity")}, Theme.DetailText);
	TintLabels({TEXT("SelectedDescription"), TEXT("TradeCategoryText"), TEXT("TradeHealLabel"), TEXT("TradeUseTimeLabel"),
		TEXT("TradePriceHeading"), TEXT("QuantityLabel"), TEXT("ContextCategory"), TEXT("ContextDescription"),
		TEXT("ContextOwned"), TEXT("ContextBalance"), TEXT("ContextQuantityLabel"), TEXT("ContextHoverHint")}, Theme.DetailSecondaryText);

	if (bStationCatalog && Theme.StationShopFilterStyle)
	{
		for (const EPDShopTab Tab : ShopTabs)
		{
			if (auto* Filter = Cast<UPDButtonBase>(Layout->GetWidgetFromName(ShopFilterName(Tab))))
				Filter->SetPresentationStyle(Theme.StationShopFilterStyle);
		}
	}
}

void UPDNPCTradePage::UpdatePurchaseButtonStyle(bool bSelling)
{
	const bool bUsePurchaseStyle = !bSelling && PurchaseButtonStyle != nullptr;
	if (!ConfirmButton || bUsingPurchaseButtonStyle == bUsePurchaseStyle) return;
	ConfirmButton->SetPresentationStyle(bUsePurchaseStyle ? PurchaseButtonStyle : TSubclassOf<UCommonButtonStyle>());
	bUsingPurchaseButtonStyle = bUsePurchaseStyle;
}

void UPDNPCTradePage::SetInventoryWidget(UUserWidget* Widget)
{
	if (Widget && (Widget == &Screen() || Widget->GetOwningLocalPlayer() != Screen().GetOwningLocalPlayer())) return;
	InventoryWidget = Widget;
	if (InventoryHost) InventoryHost->SetContent(Widget ? static_cast<UWidget*>(Widget) : InventoryFallback.Get());
	if (UWidget* Hint = PDNPCDesigner::FindWidget(&Screen(), TEXT("InventoryHint"))) Hint->SetVisibility(ESlateVisibility::Collapsed);
}

bool UPDNPCTradePage::RegisterSale(FName StackId, int32 Quantity)
{
	if (!Screen().ViewModel || Screen().IsBusy()) return false;
	SelectedSaleId = StackId;
	return Screen().ViewModel->AddSellItem(StackId, Quantity);
}

bool UPDNPCTradePage::SellFromInventory(FName StackId, int32 Quantity, int32 TargetSlot)
{
	if (!Screen().ViewModel || Screen().IsBusy() || !Screen().GetServiceTabs().Contains(EPDServiceTab::Trade)) return false;
	if (PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeCombinedBody")))
	{
		const FPDTradeItem* Stack = Screen().ViewModel->FindStack(StackId);
		if (!Stack || !Stack->bCanTrade || Quantity < 1 || Quantity > Stack->AvailableQuantity) return false;
		if (Screen().GetActiveTab() != EPDServiceTab::Trade) Screen().ShowServiceTab(EPDServiceTab::Trade);
		bOfferPinned = false;
		PreviewOfferId = NAME_None;
		Screen().ViewModel->ResetDraft();
		Screen().ViewModel->SetMode(EPDTradeMode::Sell);
		return RegisterSale(StackId, Quantity);
	}
	if (Screen().GetActiveTab() != EPDServiceTab::Trade) Screen().ShowServiceTab(EPDServiceTab::Trade);
	if (Screen().ViewModel->Mode != EPDTradeMode::Sell) Screen().ViewModel->SetMode(EPDTradeMode::Sell);
	// 놓은 판매 칸이 비어 있으면 그 칸에 둔다. 다른 묶음이 있으면 앞의 빈 칸이다.
	const FName* Occupant = TargetSlot != INDEX_NONE ? SaleSlots.FindKey(TargetSlot) : nullptr;
	if (TargetSlot >= 0 && TargetSlot < UPDTradeViewModel::SellSlotCount && (!Occupant || *Occupant == StackId))
	{
		SaleSlots.Add(StackId, TargetSlot);
	}
	// 이미 판매 칸에 있으면 남은 수량만 더한다. 다 올렸으면 그 칸을 고르기만 한다.
	const auto* Stack = Screen().ViewModel->FindStack(StackId);
	const auto* Line = Screen().ViewModel->SellLines.FindByPredicate([StackId](const auto& Entry) { return Entry.EntryId == StackId; });
	const int32 Remaining = Stack ? Stack->AvailableQuantity - (Line ? Line->Quantity : 0) : Quantity;
	const int32 ToAdd = FMath::Min(Quantity, Remaining);
	if (Line && ToAdd <= 0)
	{
		SelectedSaleId = StackId;
		Screen().Render();
		return true;
	}
	return RegisterSale(StackId, FMath::Max(ToAdd, 1));
}

void UPDNPCTradePage::OnDragEnter(UDragDropOperation* Operation)
{
	// 가방에서 끌기 시작하면 판매 칸이 보이게 판매로 바꾼다.
	if (Cast<UPDTradeDragDropOperation>(Operation) && Screen().GetActiveTab() == EPDServiceTab::Trade && Screen().ViewModel && !Screen().IsBusy() &&
		Screen().ViewModel->Mode != EPDTradeMode::Sell)
	{
		Screen().ViewModel->SetMode(EPDTradeMode::Sell);
	}
}

void UPDNPCTradePage::BuildInventoryFallback()
{
	UPDTradeViewModel* Model = Screen().ViewModel;
	if (!InventoryGrid || InventoryWidget) return;
	InventoryGrid->ClearChildren();
	if (!Model || !Model->bSnapshotKnown || !Screen().TradeItemClass) return;
	int32 Index = 0;
	for (const auto& Stack : Model->Snapshot.SellableStacks)
	{
		auto* Tile = CreateWidget<UPDTradeItemButton>(&Screen(), Screen().TradeItemClass);
		Tile->SetEntry(Stack, Stack.AvailableQuantity, true);
		const bool bCanSell = Stack.bCanTrade && Stack.AvailableQuantity > 0;
		Tile->SetIsEnabled(!Screen().IsBusy() && (Model->Mode == EPDTradeMode::Buy || bCanSell));
		Tile->SetIsInteractionEnabled(Model->Mode == EPDTradeMode::Sell && bCanSell);
		Tile->OnClicked().AddWeakLambda(this, [this, Id = Stack.EntryId] { RegisterSale(Id); });
		InventoryGrid->AddChildToUniformGrid(Tile, Index / FMath::Max(Screen().FallbackInventoryColumns, 1), Index % FMath::Max(Screen().FallbackInventoryColumns, 1)); ++Index;
	}
}

void UPDNPCTradePage::BuildItemLists()
{
	UPDTradeViewModel* Model = Screen().ViewModel;
	if (!OfferGrid) return;
	if (!Model || !Model->bSnapshotKnown)
	{
		OfferGrid->ClearChildren();
		RenderedOfferIndices.Reset();
		PreviewOfferTile.Reset();
		RenderedSnapshotRevision = -1;
		BuildInventoryFallback();
	}
	else if (RenderedSnapshotRevision != Model->Snapshot.Revision || RenderedShopId != Model->Snapshot.ShopId || RenderedMode != Model->Mode
		|| RenderedShopTab != ActiveShopTab)
	{
		const TArray<FPDTradeItem>& Offers = Model->Snapshot.Offers;
		const bool bTabs = HasShopTabs();
		const auto HasTab = [&Offers](EPDShopTab Tab) { return Offers.ContainsByPredicate([Tab](const FPDTradeItem& Offer) { return Offer.ShopTab == Tab; }); };
		if (bTabs && ActiveShopTab != EPDShopTab::Other && RenderedShopId != Model->Snapshot.ShopId && !HasTab(ActiveShopTab))
		{
			// 상점을 처음 열 때 고른 탭이 비어 있으면 품목이 있는 첫 탭을 연다. 직접 고른 빈 탭은 그대로 둔다.
			for (const EPDShopTab Tab : ShopTabs) if (HasTab(Tab)) { ActiveShopTab = Tab; break; }
		}
		OfferGrid->ClearChildren();
		RenderedOfferIndices.Reset();
		PreviewOfferTile.Reset();
		const FPDNPCTradeTheme& Theme = UPDUITheme::Get()->NPCTrade;
		for (int32 OfferIndex = 0; OfferIndex < Offers.Num(); ++OfferIndex)
		{
			const FPDTradeItem& Offer = Offers[OfferIndex];
			if (bTabs && ActiveShopTab != EPDShopTab::Other && Offer.ShopTab != ActiveShopTab) continue;
			if (!Screen().TradeItemClass) continue;
			auto* Tile = CreateWidget<UPDTradeItemButton>(&Screen(), Screen().TradeItemClass);
			Tile->SetEntry(Offer, Offer.AvailableQuantity);
			Tile->SetMinimalOffer();
			if (Theme.bEnabled)
				Tile->SetOfferSelectionOutline(Theme.SelectedOfferOutline);
			const TWeakObjectPtr<UPDTradeItemButton> WeakTile(Tile);
			Tile->OnHovered().AddWeakLambda(this, [this, Id = Offer.EntryId, WeakTile] { PreviewOffer(Id, WeakTile.Get()); });
			Tile->OnFocusReceived().AddWeakLambda(this, [this, Id = Offer.EntryId, WeakTile] { PreviewOffer(Id, WeakTile.Get(), true); });
			Tile->OnClicked().AddWeakLambda(this, [this, Id = Offer.EntryId, WeakTile] { PinOffer(Id, WeakTile.Get()); });
			if (PreviewOfferId == Offer.EntryId) PreviewOfferTile = Tile;
			const int32 Index = RenderedOfferIndices.Add(OfferIndex);
			auto* Slot = OfferGrid->AddChildToUniformGrid(Tile, Index / FMath::Max(Screen().OfferColumns, 1), Index % FMath::Max(Screen().OfferColumns, 1));
			if (Slot && PDNPCDesigner::FindWidget(&Screen(), TEXT("StationResponsiveLayout")))
				Slot->SetHorizontalAlignment(HAlign_Left);
		}
		RenderedSnapshotRevision = Model->Snapshot.Revision;
		RenderedShopId = Model->Snapshot.ShopId;
		RenderedMode = Model->Mode;
		RenderedShopTab = ActiveShopTab;
		BuildInventoryFallback();
	}
	const bool bShopTabs = HasShopTabs();
	if (bShopTabs && !bReconcilingShopSelection && Model && !Screen().IsBusy())
	{
		// 고른 품목이 지금 탭에 없으면 탭의 첫 품목을 고르고, 빈 탭이면 비운다. 보이지 않는 품목을 사지 않게 한다.
		const FPDTradeItem* Selected = Model->FindOffer(Model->SelectedOfferId);
		if (!Selected || (ActiveShopTab != EPDShopTab::Other && Selected->ShopTab != ActiveShopTab))
		{
			TGuardValue<bool> Guard(bReconcilingShopSelection, true);
			if (RenderedOfferIndices.IsEmpty()) Model->ClearSelectedOffer();
			else Model->SelectOffer(Model->Snapshot.Offers[RenderedOfferIndices[0]].EntryId);
		}
	}
	if (ShopTabRow) ShopTabRow->SetVisibility(bShopTabs ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (ShopEmptyText) ShopEmptyText->SetVisibility(bShopTabs && RenderedOfferIndices.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	for (int32 Index = 0; Index < OfferGrid->GetChildrenCount(); ++Index)
	{
		auto* Tile = Cast<UPDTradeItemButton>(OfferGrid->GetChildAt(Index));
		const int32 OfferIndex = RenderedOfferIndices.IsValidIndex(Index) ? RenderedOfferIndices[Index] : INDEX_NONE;
		if (!Tile || !Model || !Model->Snapshot.Offers.IsValidIndex(OfferIndex)) continue;
		const auto& Offer = Model->Snapshot.Offers[OfferIndex];
		const bool bStationCatalog = PDNPCDesigner::FindWidget(&Screen(), TEXT("StationCatalogLayout")) != nullptr;
		Tile->SetIsSelected(bStationCatalog ? Offer.EntryId == Model->SelectedOfferId : bOfferPinned && Offer.EntryId == PreviewOfferId, false);
		Tile->SetIsEnabled(!Screen().IsBusy() && (PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeCombinedBody")) || Model->Mode == EPDTradeMode::Buy));
	}
	if (Model && !Model->SellLines.ContainsByPredicate([this](const auto& Line) { return Line.EntryId == SelectedSaleId; }))
	{
		SelectedSaleId = Model->SellLines.IsEmpty() ? NAME_None : Model->SellLines[0].EntryId;
	}
	// 판매 줄은 놓은 칸에 그린다. 칸을 고르지 않은 줄은 앞의 빈 칸이다.
	AssignSaleSlots();
	if (!SaleGrid) return;
	TArray<FPDItemContainerEntry> SaleEntries;
	if (Model)
	{
		for (const TPair<FName, int32>& Pair : SaleSlots)
		{
			const FName StackId = Pair.Key;
			const FPDTradeLine* Line = Model->SellLines.FindByPredicate([StackId](const FPDTradeLine& Entry) { return Entry.EntryId == StackId; });
			const FPDTradeItem* Stack = Model->FindStack(StackId);
			if (!Line || !Stack) continue;
			FPDItemContainerEntry& Entry = SaleEntries.AddDefaulted_GetRef();
			Entry.SlotIndex = Pair.Value;
			Entry.Item = Stack->Item;
			if (!Entry.Item.ItemId.IsValid())
			{
				Entry.Item.ItemId = FGameplayTag::RequestGameplayTag(Stack->ItemId, false);
			}
			Entry.Item.Quantity = Line->Quantity;
		}
		SaleEntries.Sort([](const FPDItemContainerEntry& A, const FPDItemContainerEntry& B) { return A.SlotIndex < B.SlotIndex; });
	}
	// 처음에는 Screen().SaleVisibleRows줄이고, 마지막 줄까지 차면 한 줄씩 늘린다(늘 빈 칸이 하나 이상 있다). 넘치면 스크롤한다.
	const float CellSize = SaleCellSize > 0.f ? SaleCellSize : PDInventoryUI::GetPresentation(&Screen()).CellSize;
	const int32 Columns = FMath::Max(SaleColumns > 0 ? SaleColumns : PDInventoryUI::GetPresentation(&Screen()).GridColumns, 1);
	const int32 HighestSlot = SaleEntries.IsEmpty() ? INDEX_NONE : SaleEntries.Last().SlotIndex;
	const int32 Rows = FMath::Max(FMath::Max(Screen().SaleVisibleRows, 1), FMath::DivideAndRoundUp(HighestSlot + 2, Columns));
	const int32 DisplaySlots = FMath::Min(Rows * Columns, UPDTradeViewModel::SellSlotCount);
	// 판매 줄·칸 크기·칸 수가 바뀔 때만 타일을 다시 만든다. 누르는 동안 다시 만들면 끌기가 끊긴다.
	if (!PDNPCTrade::SameEntries(SaleEntries, RenderedSaleEntries) || !FMath::IsNearlyEqual(CellSize, RenderedSaleCellSize) ||
		DisplaySlots != RenderedSaleSlots)
	{
		RenderedSaleEntries = SaleEntries;
		RenderedSaleCellSize = CellSize;
		RenderedSaleSlots = DisplaySlots;
		SaleGrid->SetColumnOverride(Columns);
		SaleGrid->RefreshEntries(SaleEntries, DisplaySlots, CellSize);
		if (SaleHost) SaleHost->SetHeightOverride(FMath::Max(Screen().SaleVisibleRows, 1) * CellSize);
	}
	const int32* SelectedSlot = SaleSlots.Find(SelectedSaleId);
	SaleGrid->SetExternalSelection(SelectedSlot ? *SelectedSlot : INDEX_NONE);
}

int32 UPDNPCTradePage::GetSaleColumns() const
{
	return FMath::Max(SaleColumns > 0 ? SaleColumns : PDInventoryUI::GetPresentation(&Screen()).GridColumns, 1);
}

UDragDropOperation* UPDNPCTradePage::MakeSaleDrag(const FPDItemInstance& Item, const int32 SaleSlot)
{
	const FName* StackId = SaleSlots.FindKey(SaleSlot);
	if (!StackId || !Screen().ViewModel || Screen().IsBusy()) return nullptr;
	auto* Operation = NewObject<UPDTradeDragDropOperation>(this);
	Operation->StackId = *StackId;
	Operation->Quantity = FMath::Max(Item.Quantity, 1);
	Operation->Source = EPDTradeDragSource::Sale;
	Operation->Pivot = EDragPivot::CenterCenter;
	if (const TSubclassOf<UPDInventoryItemWidget> ItemClass = PDInventoryUI::GetPresentation(&Screen()).ItemClass.LoadSynchronous())
	{
		auto* Visual = CreateWidget<UPDInventoryItemWidget>(&Screen(), ItemClass);
		Visual->Setup(nullptr, Item, SaleSlot, RenderedSaleCellSize > 0.f ? RenderedSaleCellSize : PDInventoryUI::GetPresentation(&Screen()).CellSize);
		Visual->MakeHitTestInvisibleRecursive();
		Operation->DefaultDragVisual = Visual;
	}
	return Operation;
}

void UPDNPCTradePage::HandleSaleClick(const FPDItemInstance& Item, const int32 SaleSlot)
{
	// 타일은 그대로 두고 선택과 설명만 바꾼다(판매 줄이 같으면 Render가 타일을 다시 만들지 않는다).
	if (const FName* StackId = SaleSlots.FindKey(SaleSlot))
	{
		SelectedSaleId = *StackId;
		Screen().Render();
	}
}

void UPDNPCTradePage::HandleSaleDoubleClick(const FPDItemInstance& Item, const int32 SaleSlot)
{
	if (const FName* StackId = SaleSlots.FindKey(SaleSlot))
	{
		ReturnSaleToInventory(*StackId);
	}
}

bool UPDNPCTradePage::ReturnSaleToInventory(const FName StackId)
{
	// 판매 목록에서만 뺀다. 가방에서 빠져 보이던 수량이 돌아온다.
	return Screen().ViewModel && !Screen().IsBusy() && Screen().ViewModel->RemoveSellItem(StackId);
}

bool UPDNPCTradePage::MoveSaleSlot(const FName StackId, const int32 TargetSlot)
{
	const int32* From = SaleSlots.Find(StackId);
	if (!From || !Screen().ViewModel || Screen().IsBusy() || TargetSlot < 0 || TargetSlot >= UPDTradeViewModel::SellSlotCount) return false;
	const int32 FromSlot = *From;
	// 다른 묶음이 있으면 서로 자리를 바꾼다.
	if (const FName* Occupant = SaleSlots.FindKey(TargetSlot); Occupant && *Occupant != StackId)
	{
		const FName Other = *Occupant;
		SaleSlots.Add(Other, FromSlot);
	}
	SaleSlots.Add(StackId, TargetSlot);
	SelectedSaleId = StackId;
	Screen().Render();
	return true;
}

void UPDNPCTradePage::AssignSaleSlots()
{
	UPDTradeViewModel* Model = Screen().ViewModel;
	// 화면에서만 쓰는 칸 번호다. 판매 목록에서 빠진 줄과 겹친 칸은 지우고, 새 줄은 앞의 빈 칸에 둔다.
	TSet<int32> Used;
	for (auto It = SaleSlots.CreateIterator(); It; ++It)
	{
		const FName StackId = It.Key();
		const bool bListed = Model && Model->SellLines.ContainsByPredicate([StackId](const FPDTradeLine& Line) { return Line.EntryId == StackId; });
		if (!bListed || It.Value() < 0 || It.Value() >= UPDTradeViewModel::SellSlotCount || Used.Contains(It.Value()))
		{
			It.RemoveCurrent();
			continue;
		}
		Used.Add(It.Value());
	}
	if (!Model) return;
	for (const FPDTradeLine& Line : Model->SellLines)
	{
		if (SaleSlots.Contains(Line.EntryId)) continue;
		int32 Free = 0;
		while (Used.Contains(Free)) ++Free;
		SaleSlots.Add(Line.EntryId, Free);
		Used.Add(Free);
	}
}

int32 UPDNPCTradePage::FindSaleSlotAt(const FVector2D& ScreenPosition) const
{
	return SaleGrid && SaleGrid->IsVisible() ? SaleGrid->GetSlotAtScreenPosition(ScreenPosition) : INDEX_NONE;
}

void UPDNPCTradePage::ChangeQuantity(int32 Delta)
{
	UPDTradeViewModel* Model = Screen().ViewModel;
	if (!Model || Screen().IsBusy()) return;
	if (Model->Mode == EPDTradeMode::Buy)
	{
		const FPDQuantityRange Range(Model->GetMaxBuyQuantity());
		if (Range.IsAvailable()) Model->SetBuyQuantity(Range.Step(Model->BuyQuantity, Delta));
	}
	else if (const auto* Line = Model->SellLines.FindByPredicate([this](const auto& Entry) { return Entry.EntryId == SelectedSaleId; }))
	{
		const auto* Stack = Model->FindStack(SelectedSaleId);
		if (!Stack) return;
		const FPDQuantityRange Range(Stack->AvailableQuantity);
		if (Range.IsAvailable()) Model->SetSellQuantity(SelectedSaleId, Range.Step(Line->Quantity, Delta));
	}
}

void UPDNPCTradePage::ShowShopTab(const EPDShopTab Tab)
{
	if (Screen().IsBusy() || !HasShopTabs()) return;
	DismissOfferPreview();
	ActiveShopTab = Tab;
	Screen().Render();
}

bool UPDNPCTradePage::HasShopTabs() const
{
	return Screen().ViewModel && Screen().ViewModel->bSnapshotKnown
		&& Screen().ViewModel->Snapshot.Offers.ContainsByPredicate([](const FPDTradeItem& Offer) { return Offer.ShopTab != EPDShopTab::Other; });
}

bool UPDNPCTradePage::CanAcceptInventoryDrag(const UPDTradeDragDropOperation& Drag) const
{
	// Legacy Blueprint producers supply only StackId; the trade model validates that identity.
	if (Drag.SourceModel.IsExplicitlyNull()) return true;
	const auto* CurrentPanel = Cast<UPDTradeInventoryPanel>(InventoryWidget);
	return CurrentPanel && CurrentPanel->GetInventoryViewModel() == Drag.SourceModel.Get() && Drag.IsCurrentSource();
}

TOptional<bool> UPDNPCTradePage::OnDrop(const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	const auto* TradeDrag = Cast<UPDTradeDragDropOperation>(Operation);
	const FVector2D Position = Event.GetScreenSpacePosition();
	if (Screen().GetActiveTab() == EPDServiceTab::Trade && Screen().ViewModel && TradeDrag)
	{
		if (TradeDrag->Source == EPDTradeDragSource::Sale)
		{
			// 판매 칸에서 끌었다. 가방·창고 칸 위는 왼쪽 칸(UPDTradeInventoryPanel)이 받는다. 왼쪽 칸 빈 곳이면 판매에서만 빼고,
			// 다른 판매 칸에 놓으면 자리를 옮긴다.
			if (InventoryHost && InventoryHost->GetCachedGeometry().IsUnderLocation(Position))
			{
				return ReturnSaleToInventory(TradeDrag->StackId);
			}
			const int32 TargetSlot = FindSaleSlotAt(Position);
			return TargetSlot != INDEX_NONE && MoveSaleSlot(TradeDrag->StackId, TargetSlot);
		}
		// 가방·창고에서 끌었다. 판매 칸이나 가운데 상세 칸 어디에 놓아도 판매 칸에 올린다.
		if (!CanAcceptInventoryDrag(*TradeDrag)) return false;
		if (DetailColumn && DetailColumn->GetCachedGeometry().IsUnderLocation(Position))
		{
			return SellFromInventory(TradeDrag->StackId, TradeDrag->Quantity, FindSaleSlotAt(Position));
		}
	}
	return {};
}

void UPDNPCTradePage::UpdateSaleGridSize()
{
	// 판매 칸을 가방과 같은 규칙(설정 칸 크기에 가까운 칸으로 빈틈없이)으로 가운데 칸 너비에 맞춘다. 너비가 바뀔 때만 다시 잰다.
	// 스크롤 막대는 늘 자리를 차지하므로 그 너비를 뺀다.
	const UScrollBox* SaleScroll = SaleHost ? Cast<UScrollBox>(SaleHost->GetContent()) : nullptr;
	const float ScrollbarWidth = SaleScroll
		? SaleScroll->GetScrollbarThickness().X + SaleScroll->GetScrollbarPadding().Left + SaleScroll->GetScrollbarPadding().Right : 0.f;
	const float Width = DetailColumn ? DetailColumn->GetCachedGeometry().GetLocalSize().X - ScrollbarWidth : 0.f;
	int32 Columns = 0;
	float Cell = 0.f;
	if (Width > 1.f && !FMath::IsNearlyEqual(Width, SaleFittedWidth, 1.f) && PDInventoryUI::FitCellsToWidth(Width, Columns, Cell, &Screen()))
	{
		SaleFittedWidth = Width;
		SaleColumns = Columns;
		SaleCellSize = Cell;
		Screen().Render();
	}
}

void UPDNPCTradePage::UpdateOfferGridSize()
{
	if (!PDNPCDesigner::FindWidget(&Screen(), TEXT("StationResponsiveLayout"))) return;
	const auto* Bounds = Cast<USizeBox>(PDNPCDesigner::FindWidget(&Screen(), TEXT("OfferGridBounds")));
	if (!Bounds || Bounds->GetCachedGeometry().GetLocalSize().X <= 1.f) return;
	const auto* TileClass = Screen().TradeItemClass.Get();
	const auto* DefaultTile = TileClass ? Cast<UPDTradeItemButton>(TileClass->GetDefaultObject()) : nullptr;
	const auto* TileBounds = DefaultTile ? Cast<USizeBox>(DefaultTile->GetWidgetFromName(TEXT("SizeBox_0"))) : nullptr;
	const float TileWidth = TileBounds ? TileBounds->GetWidthOverride() : 128.f;
	const float Padding = OfferGrid ? OfferGrid->GetSlotPadding().Right : 0.f;
	const int32 Columns = FMath::Clamp(FMath::FloorToInt(Bounds->GetCachedGeometry().GetLocalSize().X / FMath::Max(TileWidth + Padding, 1.f)), 2, FMath::Clamp(Screen().MaxOfferColumns, 2, 8));
	if (Columns == Screen().OfferColumns) return;
	Screen().OfferColumns = Columns;
	RenderedSnapshotRevision = -1;
	Screen().Render();
}

void UPDNPCTradePage::UpdateTabSelection()
{
	for (auto* Button : {BuyTab.Get(), SellTab.Get()})
	{
		if (Button)
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
		}
	}
	if (BuyTab) BuyTab->SetIsSelected(!Screen().ViewModel || Screen().ViewModel->Mode == EPDTradeMode::Buy, false);
	if (SellTab) SellTab->SetIsSelected(Screen().ViewModel && Screen().ViewModel->Mode == EPDTradeMode::Sell, false);
	// 탭 줄이 숨겨진 상점(분류 없음)에서는 어떤 상점 탭도 선택 상태로 두지 않는다.
	const bool bShopTabs = HasShopTabs();
	for (int32 Index = 0; Index < ShopTabButtons.Num(); ++Index)
	{
		if (UPDButtonBase* Button = ShopTabButtons[Index])
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
			Button->SetIsSelected(bShopTabs && ShopTabs[Index] == ActiveShopTab, false);
			Button->SetIsEnabled(!Screen().IsBusy());
		}
	}
}

void UPDNPCTradePage::Refresh()
{
	UPDTradeViewModel* Model = Screen().ViewModel;
	if (!TradeSwitcher) return;
	const bool bBusy = Screen().IsBusy();
	const bool bSell = Model && Model->Mode == EPDTradeMode::Sell;
	const bool bTradeShown = !Screen().IsDialogShown() && Screen().GetActiveTab() == EPDServiceTab::Trade;
	const bool bMinimalBuy = IsMinimalBuyShown();
	const bool bCombined = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeCombinedBody")) != nullptr;
	const bool bStationCatalog = PDNPCDesigner::FindWidget(&Screen(), TEXT("StationCatalogLayout")) != nullptr;
	if (UWidget* Hint = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeBrowseHint"))) Hint->SetVisibility(bMinimalBuy ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (UWidget* Modes = PDNPCDesigner::FindWidget(&Screen(), TEXT("ModeTabs")))
		Modes->SetVisibility(bTradeShown && (!bCombined || bStationCatalog) ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (bStationCatalog)
	{
		if (UWidget* Shop = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeShopPanel"))) Shop->SetVisibility(bSell ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
		if (UWidget* Inventory = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeInventoryPanel"))) Inventory->SetVisibility(bSell ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (auto* Toggle = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeInventoryToggle"))))
	{
		Toggle->SetVisibility(bTradeShown && !bSell && !bCombined ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		Toggle->SetIsEnabled(!bBusy);
		Toggle->SetButtonText(bShowInventoryInBuy ? NSLOCTEXT("PADO.NPC", "TradeShowShop", "상점 보기") : NSLOCTEXT("PADO.NPC", "TradeShowBag", "가방 보기"));
	}
	if (!bTradeShown)
	{
		RefreshOfferPreview();
		return;
	}

	if (UWidget* Details = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeDetailsPanel"))) Details->SetVisibility(bMinimalBuy ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	if (auto* Sources = Cast<UWidgetSwitcher>(PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeSources"))))
		Sources->SetActiveWidgetIndex(bSell || bShowInventoryInBuy ? 1 : 0);
	BuildItemLists();
	TradeSwitcher->SetActiveWidgetIndex(bSell ? 1 : 0);
	UpdateTabSelection();
	const auto* Item = Model ? (bSell ? Model->FindStack(SelectedSaleId) : Model->FindOffer(Model->SelectedOfferId)) : nullptr;
	SelectedName->SetText(Item ? Item->DisplayName : TradeText(bSell ? TEXT("Sell.Title") : TEXT("Item.Select")));
	// 아이템을 고르기 전에는 NPC가 무엇을 파는지 설명한다.
	const TArray<FText>* TradeLines = Screen().TabLines.Find(EPDServiceTab::Trade);
	SelectedDescription->SetText(Item ? Item->Description : bSell ? TradeText(TEXT("Sell.Hint")) :
		TradeLines && !TradeLines->IsEmpty() ? FText::Join(FText::FromString(TEXT("\n")), *TradeLines) : TradeText(TEXT("Shop.Empty")));
	if (bCombined)
	{
		SelectedDescription->SetText(Item ? bStationCatalog ? Item->Description : (bSell ? NSLOCTEXT("PADO.NPC", "OwnedSaleSource", "내 보유품 · 판매") : NSLOCTEXT("PADO.NPC", "ShopBuySource", "상점 · 구매")) : FText::GetEmpty());
		if (UWidget* Details = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeDetailsPanel"))) Details->SetVisibility(bStationCatalog || (Item && (bSell || bOfferPinned)) ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (UWidget* OldTop = PDNPCDesigner::FindWidget(&Screen(), TEXT("DetailTop"))) OldTop->SetVisibility(bStationCatalog ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (bStationCatalog)
	{
		if (auto* Category = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeCategoryText")))) Category->SetText(Item ? Item->Category : FText::GetEmpty());
		if (auto* Reason = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeActionReason"))))
		{
			const FText Message = Screen().IsServiceLocked() ? UPDServiceViewModel::Text(TEXT("Reject.ReadyLocked"))
				: bBusy ? UPDServiceViewModel::Text(TEXT("Status.Pending")) : Item && Item->bLocked ? Item->UnavailableReason
				: Item && !Item->bAffordable && !bSell ? UPDServiceViewModel::Text(TEXT("Reject.NotEnoughMoney")) : FText::GetEmpty();
			Reason->SetText(Message);
			Reason->SetVisibility(Message.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
			if (UWidget* Band = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeActionReasonBand")))
				Band->SetVisibility(Message.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
	}
	if (UWidget* DescriptionHost = PDNPCDesigner::FindWidget(&Screen(), TEXT("ItemDescriptionHost")))
		DescriptionHost->SetVisibility(SelectedDescription->GetText().IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	// The WBP owns the visual rows; reuse the real item summary for their values.
	if (PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeAttributes")))
	{
		FPDItemInstance Preview = Item ? Item->Item : FPDItemInstance();
		if (Item && !Preview.ItemId.IsValid()) Preview.ItemId = FGameplayTag::RequestGameplayTag(Item->ItemId, false);
		Preview.Quantity = 1;
		const FPDItemTooltipData Summary = Item ? PDItemPresentation::MakeTooltip(&Screen(), Preview) : FPDItemTooltipData();
		const auto Value = [this](const TCHAR* Name, const FText& Text)
		{
			if (auto* Block = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(&Screen(), Name)))
			{
				Block->SetText(Text);
				Block->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
			}
		};
		Value(TEXT("TradeAttributes"), Summary.EquipmentStats);
		Value(TEXT("TradeHealValue"), Summary.HealAmount);
		Value(TEXT("TradeUseTimeValue"), Summary.UseTime);
		for (const auto& Row : {TPair<const TCHAR*, bool>(TEXT("TradeHealRow"), !Summary.HealAmount.IsEmpty()),
			TPair<const TCHAR*, bool>(TEXT("TradeUseTimeRow"), !Summary.UseTime.IsEmpty())})
			if (UWidget* Widget = PDNPCDesigner::FindWidget(&Screen(), Row.Key))
				Widget->SetVisibility(Row.Value ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (!bSell)
	{
		auto* Texture = Item ? Item->Icon.LoadSynchronous() : nullptr;
		if (UWidget* IconHost = PDNPCDesigner::FindWidget(&Screen(), TEXT("SelectedIconSize")))
			IconHost->SetVisibility(Texture && Screen().bShowLargeDetailIcon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (Texture)
		{
			PDItemPresentation::SetItemIcon(*SelectedImage, Texture);
			SelectedImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else SelectedImage->SetVisibility(ESlateVisibility::Hidden);
	}
	int32 Quantity = Model ? Model->BuyQuantity : 1;
	int32 MaxQuantity = Model ? Model->GetMaxBuyQuantity() : 0;
	if (bSell)
	{
		const auto* Line = Model->SellLines.FindByPredicate([this](const auto& Entry) { return Entry.EntryId == SelectedSaleId; });
		Quantity = Line ? Line->Quantity : 0;
		MaxQuantity = Item ? Item->AvailableQuantity : 0;
	}
	QuantityLabel->SetText(!bSell && Item && Item->UnitsPerPurchase>1 ? UPDTradeViewModel::DescribeQuantity(Item,Quantity) : TradeText(bSell ? TEXT("Quantity.Sell") : TEXT("Quantity.Buy")));
	QuantityText->SetText(FText::AsNumber(Quantity));
	const auto QuantityVisibility = FPDQuantityRange(MaxQuantity).HasChoice() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
	QuantityLabel->SetVisibility(QuantityVisibility);
	QuantityText->SetVisibility(QuantityVisibility);
	if (MinusButton) MinusButton->SetVisibility(QuantityVisibility);
	if (PlusButton) PlusButton->SetVisibility(QuantityVisibility);
	int64 Total = 0;
	// 미리보기(거래 연결 전)는 가격·크레딧이 없다. 0으로 보이지 않게 "확인 필요"로 둔다.
	const bool bPricesKnown = Model && Model->bSnapshotKnown && !Model->Snapshot.bPreviewOnly;
	const bool bHasTotal = bPricesKnown && Model->GetTotalPrice(Total);
	TotalText->SetText(bHasTotal ? FText::Format(TradeText(bSell ? TEXT("Price.Sell") : TEXT("Price.Buy")), FText::AsNumber(Total)) : TradeText(TEXT("Price.Unknown")));
	if (MinusButton) MinusButton->SetIsEnabled(!bBusy && Quantity > 1);
	if (PlusButton) PlusButton->SetIsEnabled(!bBusy && Quantity < MaxQuantity);
	if (ConfirmButton)
	{
		UpdatePurchaseButtonStyle(bSell);
		ConfirmButton->SetButtonText(TradeText(bSell ? TEXT("Button.SellConfirm") : TEXT("Button.BuyConfirm")));
		if (bCombined && bHasTotal) ConfirmButton->SetButtonText(FText::Format(bSell ? NSLOCTEXT("PADO.NPC", "DirectSellUnit", "{0} 판매 · ◇ {1}") : NSLOCTEXT("PADO.NPC", "DirectBuyUnit", "{0} 구매 · ◇ {1}"), UPDTradeViewModel::DescribeCount(bSell ? nullptr : Item, Quantity), FText::AsNumber(Total)));
		ConfirmButton->SetIsEnabled(Model && Model->CanConfirm());
	}
	if (ResetButton) ResetButton->SetIsEnabled(!bBusy);
	if (BuyTab) BuyTab->SetIsEnabled(!bBusy);
	if (SellTab) SellTab->SetIsEnabled(!bBusy);
	// The temporary inventory list must also lock while a request is in flight.
	if (InventoryFallback) InventoryFallback->SetIsEnabled(!bBusy);
	if (InventoryWidget) InventoryWidget->SetIsEnabled(!bBusy);
	RefreshOfferPreview();
}
