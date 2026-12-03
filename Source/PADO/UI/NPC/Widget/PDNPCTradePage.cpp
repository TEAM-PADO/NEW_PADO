#include "UI/NPC/Widget/PDNPCTradePage.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"

#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDQuantityRules.h"
#include "UI/Common/PDUITheme.h"
#include "CommonTextBlock.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Engine/Texture2D.h"
#include "Widgets/SWidget.h"
#include "UI/Inventory/PDItemStatRowWidget.h"
#include "UI/Common/PDItemIconImage.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "Components/PanelWidget.h"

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
}

void UPDNPCTradePage::ResetPreview()
{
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
	NPC_BIND(UUniformGridPanel, OfferGrid, "OfferGrid");
	NPC_BIND(UHorizontalBox, ShopTabRow, "ShopTabs");
	NPC_BIND(UCommonTextBlock, ShopEmptyText, "ShopEmptyText");
#define NPC_SELF(Type, Field) NPC_BIND(Type, Field, #Field)
	NPC_SELF(UCommonTextBlock, SelectedName); NPC_SELF(UCommonTextBlock, SelectedDescription);
	NPC_SELF(UCommonTextBlock, QuantityText); NPC_SELF(UCommonTextBlock, QuantityLabel);
	NPC_SELF(UCommonTextBlock, TotalText);
	NPC_SELF(UImage, SelectedImage);
	NPC_SELF(UPDButtonBase, MinusButton); NPC_SELF(UPDButtonBase, PlusButton);
	NPC_SELF(UPDButtonBase, ConfirmButton); NPC_SELF(UPDButtonBase, ResetButton);
#undef NPC_SELF
#undef NPC_BIND
	if (!ensureMsgf(OfferGrid && SelectedName, TEXT("NPC layout is missing required trade controls."))) return false;
	if (UUserWidget* Layout = PDNPCDesigner::GetLayout(&Screen())) Screen().PurchaseAppearance.Apply(*Layout);
	ApplyPurchaseButtonStyle();
	if (bBind)
	{
		ShopTabButtons.Reset();
		for (const EPDShopTab Tab : ShopTabs)
		{
			auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(&Screen(), ShopFilterName(Tab)));
			if (Button) Button->OnClicked().AddWeakLambda(this, [this, Tab] { ShowShopTab(Tab); });
			ShopTabButtons.Add(Button);
		}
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
	}
	return true;
}

void UPDNPCTradePage::ApplyPurchaseButtonStyle()
{
	if (ConfirmButton)
		ConfirmButton->SetPresentationStyle(FPDUIChromeBindings::ResolveButton(*ConfirmButton, Screen().PurchaseConfirmStyle));
}

void UPDNPCTradePage::ReleaseOfferTileSlateResources()
{
	DetachedOfferSlate.Reset();
}

void UPDNPCTradePage::ResetOfferTiles()
{
	if (OfferGrid) OfferGrid->ClearChildren();
	ReleaseOfferTileSlateResources();
	OfferTiles.Reset();
	RenderedOfferIndices.Reset();
	PreviewOfferTile.Reset();
	RenderedSnapshotRevision = -1;
}

void UPDNPCTradePage::ReconcileOfferTiles(const FPDTradeSnapshot& Snapshot, bool bHasTabs)
{
	if (RenderedShopId != Snapshot.ShopId) ResetOfferTiles();
	if (RenderedSnapshotRevision != Snapshot.Revision)
	{
		TSet<FName> CurrentIds;
		CurrentIds.Reserve(Snapshot.Offers.Num());
		for (const auto& Offer : Snapshot.Offers) CurrentIds.Add(Offer.EntryId);
		for (auto It = OfferTiles.CreateIterator(); It; ++It)
		{
			if (CurrentIds.Contains(It.Key())) continue;
			It.Value()->RemoveFromParent();
			DetachedOfferSlate.Remove(It.Value().Get());
			It.RemoveCurrent();
		}
	}

	RenderedOfferIndices.Reset();
	PreviewOfferTile.Reset();
	TArray<UPDTradeItemButton*, TInlineAllocator<32>> VisibleTiles;
	const auto TileClass = Screen().TradeItemClass;
	for (int32 Index = 0; Index < Snapshot.Offers.Num(); ++Index)
	{
		const auto& Offer = Snapshot.Offers[Index];
		if (!TileClass || (bHasTabs && ActiveShopTab != EPDShopTab::Other && Offer.ShopTab != ActiveShopTab)) continue;
		auto* Tile = OfferTiles.FindRef(Offer.EntryId).Get();
		if (!Tile)
		{
			Tile = CreateWidget<UPDTradeItemButton>(&Screen(), TileClass);
			if (!Tile) continue;
			OfferTiles.Add(Offer.EntryId, Tile);
			const TWeakObjectPtr<UPDTradeItemButton> WeakTile(Tile);
			Tile->OnHovered().AddWeakLambda(this, [this, Id = Offer.EntryId, WeakTile] { PreviewOffer(Id, WeakTile.Get()); });
			Tile->OnFocusReceived().AddWeakLambda(this, [this, Id = Offer.EntryId, WeakTile] { PreviewOffer(Id, WeakTile.Get(), true); });
			Tile->OnClicked().AddWeakLambda(this, [this, Id = Offer.EntryId, WeakTile] { PinOffer(Id, WeakTile.Get()); });
		}
		Tile->SetCatalogOffer(Offer);
		if (PreviewOfferId == Offer.EntryId) PreviewOfferTile = Tile;
		VisibleTiles.Add(Tile);
		RenderedOfferIndices.Add(Index);
	}

	// Keep the longest prefix already in grid order. Retained Slate trees avoid rebuilding detached tiles.
	int32 Kept = 0;
	for (UWidget* Child : OfferGrid->GetAllChildren())
	{
		if (VisibleTiles.IsValidIndex(Kept) && Child == VisibleTiles[Kept])
		{
			++Kept;
			continue;
		}
		if (auto* Tile = Cast<UPDTradeItemButton>(Child))
		{
			if (const auto Slate = Tile->GetCachedWidget()) DetachedOfferSlate.Add(Tile, Slate);
		}
		OfferGrid->RemoveChild(Child);
	}

	const int32 Columns = FMath::Max(Screen().OfferColumns, 1);
	const bool bAlignLeft = PDNPCDesigner::FindWidget(&Screen(), TEXT("StationResponsiveLayout")) != nullptr;
	for (int32 Index = 0; Index < VisibleTiles.Num(); ++Index)
	{
		auto* Tile = VisibleTiles[Index];
		const int32 Row = Index / Columns;
		const int32 Column = Index % Columns;
		if (Index < Kept)
		{
			auto* Slot = CastChecked<UUniformGridSlot>(Tile->Slot);
			if (Slot->GetRow() != Row) Slot->SetRow(Row);
			if (Slot->GetColumn() != Column) Slot->SetColumn(Column);
		}
		else
		{
			auto* Slot = OfferGrid->AddChildToUniformGrid(Tile, Row, Column);
			if (Slot && bAlignLeft) Slot->SetHorizontalAlignment(HAlign_Left);
			if (Slot) DetachedOfferSlate.Remove(Tile);
		}
	}
}

void UPDNPCTradePage::BuildItemLists()
{
	UPDTradeViewModel* Model = Screen().ViewModel;
	if (!OfferGrid) return;
	if (!Model || !Model->bSnapshotKnown)
	{
		ResetOfferTiles();
	}
	else if (RenderedSnapshotRevision != Model->Snapshot.Revision || RenderedShopId != Model->Snapshot.ShopId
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
		ReconcileOfferTiles(Model->Snapshot, bTabs);
		RenderedSnapshotRevision = Model->Snapshot.Revision;
		RenderedShopId = Model->Snapshot.ShopId;
		RenderedShopTab = ActiveShopTab;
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
	const bool bStationCatalog = PDNPCDesigner::FindWidget(&Screen(), TEXT("StationCatalogLayout")) != nullptr;
	const bool bOffersEnabled = Model && !Screen().IsBusy();
	for (int32 Index = 0; Index < OfferGrid->GetChildrenCount(); ++Index)
	{
		auto* Tile = Cast<UPDTradeItemButton>(OfferGrid->GetChildAt(Index));
		const int32 OfferIndex = RenderedOfferIndices.IsValidIndex(Index) ? RenderedOfferIndices[Index] : INDEX_NONE;
		if (!Tile || !Model || !Model->Snapshot.Offers.IsValidIndex(OfferIndex)) continue;
		const auto& Offer = Model->Snapshot.Offers[OfferIndex];
		Tile->SetIsSelected(bStationCatalog ? Offer.EntryId == Model->SelectedOfferId : bOfferPinned && Offer.EntryId == PreviewOfferId, false);
		Tile->SetIsEnabled(bOffersEnabled);
	}
}

void UPDNPCTradePage::ChangeQuantity(int32 Delta)
{
	UPDTradeViewModel* Model = Screen().ViewModel;
	if (!Model || Screen().IsBusy()) return;
	const FPDQuantityRange Range(Model->GetMaxBuyQuantity());
	if (Range.IsAvailable()) Model->SetBuyQuantity(Range.Step(Model->BuyQuantity, Delta));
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
	if (!OfferGrid) return;
	UPDTradeViewModel* Model = Screen().ViewModel;
	const bool bBusy = Screen().IsBusy();
	const bool bTradeShown = !Screen().IsDialogShown() && Screen().GetActiveTab() == EPDServiceTab::Trade;
	const bool bMinimalBuy = IsMinimalBuyShown();
	const bool bCombined = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeCombinedBody")) != nullptr;
	const bool bStationCatalog = PDNPCDesigner::FindWidget(&Screen(), TEXT("StationCatalogLayout")) != nullptr;
	if (UWidget* Hint = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeBrowseHint"))) Hint->SetVisibility(bMinimalBuy ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (!bTradeShown)
	{
		RefreshOfferPreview();
		return;
	}

	if (UWidget* Details = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeDetailsPanel"))) Details->SetVisibility(bMinimalBuy ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	BuildItemLists();
	UpdateTabSelection();
	const auto* Item = Model ? Model->FindOffer(Model->SelectedOfferId) : nullptr;
	SelectedName->SetText(Item ? Item->DisplayName : TradeText(TEXT("Item.Select")));
	// 아이템을 고르기 전에는 NPC가 무엇을 파는지 설명한다.
	const TArray<FText>* TradeLines = Screen().TabLines.Find(EPDServiceTab::Trade);
	SelectedDescription->SetText(Item ? Item->Description :
		TradeLines && !TradeLines->IsEmpty() ? FText::Join(FText::FromString(TEXT("\n")), *TradeLines) : TradeText(TEXT("Shop.Empty")));
	if (bCombined)
	{
		SelectedDescription->SetText(Item ? bStationCatalog ? Item->Description : NSLOCTEXT("PADO.NPC", "ShopBuySource", "상점 · 구매") : FText::GetEmpty());
		if (UWidget* Details = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeDetailsPanel"))) Details->SetVisibility(bStationCatalog || (Item && bOfferPinned) ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (UWidget* OldTop = PDNPCDesigner::FindWidget(&Screen(), TEXT("DetailTop"))) OldTop->SetVisibility(bStationCatalog ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (bStationCatalog)
	{
		if (auto* Category = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeCategoryText")))) Category->SetText(Item ? Item->Category : FText::GetEmpty());
		if (auto* Reason = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeActionReason"))))
		{
			const bool bInsufficientCredits = !Screen().IsServiceLocked() && !bBusy && Item && !Item->bLocked && !Item->bAffordable;
			const FText Message = Screen().IsServiceLocked() ? UPDServiceViewModel::Text(TEXT("Reject.ReadyLocked"))
				: bBusy ? UPDServiceViewModel::Text(TEXT("Status.Pending"))
				: bInsufficientCredits ? UPDServiceViewModel::Text(TEXT("Reject.NotEnoughMoney")) : FText::GetEmpty();
			Reason->SetText(Message);
			Reason->SetVisibility(Message.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
			if (auto* Mark = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeActionReasonBandMark"))))
			{
				const FLinearColor Ink = bInsufficientCredits ? UPDUITheme::Resolve(Mark)->Negative
					: FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::SecondaryText, FLinearColor::White, Mark);
				Mark->SetColorAndOpacity(FSlateColor(Ink));
			}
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
		auto* StatList = Cast<UPanelWidget>(PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeStatList")));
		const bool bStatBars = StatList && Screen().StatRowClass;
		if (bStatBars)
		{
			TArray<FPDItemStatLine> Lines = Summary.StatLines;
			if (Item)
			{
				// Weight closes the list as a plain value: heavier is not better or worse.
				FPDItemStatLine& Weight = Lines.AddDefaulted_GetRef();
				Weight.Key = TEXT("Weight");
				Weight.Label = PDInventoryUI::GetText(TEXT("Tooltip.WeightLabel"));
				Weight.Value = Summary.TotalWeight;
			}
			PDItemPresentation::ApplyStatLines(Screen(), StatList, Screen().StatRowClass, Lines);
		}
		else if (StatList) StatList->SetVisibility(ESlateVisibility::Collapsed);
		Value(TEXT("TradeTagsText"), Summary.Tags);
		Value(TEXT("TradeAttributes"), bStatBars ? FText::GetEmpty() : Summary.EquipmentStats);
		Value(TEXT("TradeHealValue"), Summary.HealAmount);
		Value(TEXT("TradeUseTimeValue"), Summary.UseTime);
		for (const auto& Row : {TPair<const TCHAR*, bool>(TEXT("TradeHealRow"), !bStatBars && !Summary.HealAmount.IsEmpty()),
			TPair<const TCHAR*, bool>(TEXT("TradeUseTimeRow"), !bStatBars && !Summary.UseTime.IsEmpty())})
			if (UWidget* Widget = PDNPCDesigner::FindWidget(&Screen(), Row.Key))
				Widget->SetVisibility(Row.Value ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	auto* Texture = Item ? Item->Icon.LoadSynchronous() : nullptr;
	if (UWidget* IconHost = PDNPCDesigner::FindWidget(&Screen(), TEXT("SelectedIconSize")))
		IconHost->SetVisibility(Texture && Screen().bShowLargeDetailIcon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (Texture)
	{
		// Framed icons size themselves to the painted area; plain images keep the station's match-size behavior.
		const auto* FramedIcon = Cast<UPDItemIconImage>(SelectedImage);
		if (bStationCatalog && !(FramedIcon && FramedIcon->bFrameToContent)) SelectedImage->SetBrushFromTexture(Texture, true);
		else PDItemPresentation::SetItemIcon(*SelectedImage, Texture);
		SelectedImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else SelectedImage->SetVisibility(ESlateVisibility::Hidden);
	int32 Quantity = Model ? Model->BuyQuantity : 1;
	int32 MaxQuantity = Model ? Model->GetMaxBuyQuantity() : 0;
	QuantityLabel->SetText(Item && Item->UnitsPerPurchase > 1 ? UPDTradeViewModel::DescribeQuantity(Item, Quantity) : TradeText(TEXT("Quantity.Buy")));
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
	TotalText->SetText(bHasTotal ? FText::Format(TradeText(TEXT("Price.Buy")), FText::AsNumber(Total)) : TradeText(TEXT("Price.Unknown")));
	if (MinusButton) MinusButton->SetIsEnabled(!bBusy && Quantity > 1);
	if (PlusButton) PlusButton->SetIsEnabled(!bBusy && Quantity < MaxQuantity);
	if (ConfirmButton)
	{
		ConfirmButton->SetButtonText(TradeText(TEXT("Button.BuyConfirm")));
		if (bCombined && !bStationCatalog && bHasTotal) ConfirmButton->SetButtonText(FText::Format(NSLOCTEXT("PADO.NPC", "DirectBuyUnit", "{0} 구매 · ◇ {1}"), UPDTradeViewModel::DescribeCount(Item, Quantity), FText::AsNumber(Total)));
		ConfirmButton->SetIsEnabled(Model && Model->CanConfirm());
	}
	if (ResetButton) ResetButton->SetIsEnabled(!bBusy);
	RefreshOfferPreview();
}
