#include "UI/NPC/Widget/PDNPCTradePage.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"

#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/Common/PDButtonBase.h"
#include "CommonTextBlock.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/UniformGridPanel.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"

bool UPDNPCTradePage::IsMinimalBuyShown() const
{
	if (PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeCombinedBody"))) return false;
	return !Screen().IsDialogShown() && Screen().GetActiveTab() == EPDServiceTab::Trade && !bShowInventoryInBuy
		&& (!Screen().ViewModel || Screen().ViewModel->Mode == EPDTradeMode::Buy);
}

void UPDNPCTradePage::PreviewOffer(FName EntryId, UPDTradeItemButton* Tile, bool bFromFocus)
{
	if (!Tile || Tile->GetParent() != OfferGrid.Get() || !IsMinimalBuyShown() || bOfferPinned || Screen().IsBusy()
		|| !Screen().ViewModel || !Screen().ViewModel->FindOffer(EntryId)) return;
	PreviewOfferId = EntryId;
	PreviewOfferTile = Tile;
	bOfferPreviewFromFocus = bFromFocus;
	PreviewLeaveTime = 0.;
	RefreshOfferPreview();
}

void UPDNPCTradePage::PinOffer(FName EntryId, UPDTradeItemButton* Tile)
{
	const bool bCombined = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeCombinedBody")) != nullptr;
	if (!Tile || Tile->GetParent() != OfferGrid.Get() || (!bCombined && !IsMinimalBuyShown()) || Screen().IsBusy()
		|| !Screen().ViewModel || !Screen().ViewModel->FindOffer(EntryId)) return;
	if (bCombined)
	{
		Screen().ViewModel->ResetDraft();
		Screen().ViewModel->SetMode(EPDTradeMode::Buy);
	}
	if (!bOfferPinned) Screen().CapturePopupFocus();
	PreviewOfferId = EntryId;
	PreviewOfferTile = Tile;
	bOfferPinned = true;
	bOfferPreviewFromFocus = false;
	Screen().ViewModel->SelectOffer(EntryId);
	Screen().Render();
}

bool UPDNPCTradePage::DismissOfferPreview()
{
	if (PreviewOfferId.IsNone() || Screen().IsBusy()) return false;
	const bool bRestoreFocus = bOfferPinned;
	PreviewOfferId = NAME_None;
	PreviewOfferTile.Reset();
	bOfferPinned = false;
	bOfferPreviewFromFocus = false;
	PreviewLeaveTime = 0.;
	Screen().Render();
	if (bRestoreFocus) Screen().RestorePopupFocus();
	return true;
}

void UPDNPCTradePage::RefreshOfferPreview()
{
	const UPDTradeViewModel* Model = Screen().ViewModel;
	if (PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeCombinedBody")))
	{
		if (UWidget* Card = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradePopover"))) Card->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	UWidget* Card = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradePopover"));
	if (!Card) return;
	const FPDTradeItem* Item = Model ? Model->FindOffer(PreviewOfferId) : nullptr;
	if (!IsMinimalBuyShown() || !Item || !PreviewOfferTile.IsValid())
	{
		Card->SetVisibility(ESlateVisibility::Collapsed);
		PreviewOfferId = NAME_None;
		PreviewOfferTile.Reset();
		bOfferPinned = false;
		bOfferPreviewFromFocus = false;
		return;
	}
	Card->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	const auto Text = [this](const TCHAR* Name, FText Value)
	{
		if (auto* Label = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(&Screen(), FName(Name))))
		{
			Label->SetText(Value);
			Label->SetVisibility(Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
	};
	Text(TEXT("ContextName"), Item->DisplayName);
	FText Category;
	switch (Item->ShopTab)
	{
	case EPDShopTab::Weapon: Category = UPDTradeViewModel::Text(TEXT("Shop.Tab.Weapon")); break;
	case EPDShopTab::Ammo: Category = UPDTradeViewModel::Text(TEXT("Shop.Tab.Ammo")); break;
	case EPDShopTab::Gear: Category = UPDTradeViewModel::Text(TEXT("Shop.Tab.Gear")); break;
	case EPDShopTab::Consumable: Category = UPDTradeViewModel::Text(TEXT("Shop.Tab.Consumable")); break;
	default: break;
	}
	Text(TEXT("ContextCategory"), Category);
	Text(TEXT("ContextDescription"), Item->Description);
	int64 Owned = 0;
	for (const FPDTradeItem& Stack : Model->Snapshot.SellableStacks)
		if (Stack.ItemId == Item->ItemId) Owned += Stack.AvailableQuantity;
	Text(TEXT("ContextOwned"), FText::Format(NSLOCTEXT("PADO.NPC", "ContextOwned", "보유 {0}"), FText::AsNumber(Owned)));
	const bool bPricesKnown = !Model->Snapshot.bPreviewOnly;
	Text(TEXT("ContextPrice"), bPricesKnown
		? FText::Format(Item->UnitsPerPurchase > 1 ? NSLOCTEXT("PADO.NPC", "AmmoBundlePrice", "묶음 가격 · ◇ {0}") : NSLOCTEXT("PADO.NPC", "ContextPrice", "가격 · ◇ {0}"), FText::AsNumber(Item->UnitPrice))
		: UPDTradeViewModel::Text(TEXT("Price.Unknown")));
	if (UWidget* Actions = PDNPCDesigner::FindWidget(&Screen(), TEXT("ContextActions")))
		Actions->SetVisibility(bOfferPinned ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (UWidget* Hint = PDNPCDesigner::FindWidget(&Screen(), TEXT("ContextHoverHint")))
		Hint->SetVisibility(bOfferPinned ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	const bool bBusy = Screen().IsBusy();
	const int32 Maximum = Model->GetMaxBuyQuantity();
	Text(TEXT("ContextQuantity"), UPDTradeViewModel::DescribeQuantity(Item, Model->BuyQuantity));
	int64 Total = 0;
	const bool bTotalKnown = bPricesKnown && Model->GetTotalPrice(Total);
	Text(TEXT("ContextTotal"), bTotalKnown
		? FText::Format(NSLOCTEXT("PADO.NPC", "ContextTotal", "총액 · ◇ {0}"), FText::AsNumber(Total))
		: UPDTradeViewModel::Text(TEXT("Price.Unknown")));
	Text(TEXT("ContextBalance"), bTotalKnown && Total <= Model->Snapshot.Credits
		? FText::Format(NSLOCTEXT("PADO.NPC", "ContextBalance", "구매 후 잔액 · ◇ {0}"), FText::AsNumber(Model->Snapshot.Credits - Total))
		: NSLOCTEXT("PADO.NPC", "ContextBalanceUnknown", "구매 후 잔액 · —"));
	for (const auto& Action : {TPair<const TCHAR*, bool>(TEXT("ContextMinus"), Model->BuyQuantity > 1),
		TPair<const TCHAR*, bool>(TEXT("ContextPlus"), Model->BuyQuantity < Maximum),
		TPair<const TCHAR*, bool>(TEXT("ContextMax"), Maximum > 0 && Model->BuyQuantity != Maximum)})
	{
		if (auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(&Screen(), FName(Action.Key)))) Button->SetIsEnabled(!bBusy && Action.Value);
	}
	if (auto* Confirm = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(&Screen(), TEXT("ContextConfirm"))))
	{
		Confirm->SetButtonText(FText::Format(NSLOCTEXT("PADO.NPC", "ContextBuyUnit", "{0} 구매 · ◇ {1}"),
			UPDTradeViewModel::DescribeCount(Item, Model->BuyQuantity), FText::AsNumber(bTotalKnown ? Total : 0)));
		Confirm->SetIsEnabled(bOfferPinned && Model->CanConfirm());
	}
	FText Reason;
	if (Screen().IsServiceLocked() || !Item->bCanTrade) Reason = NSLOCTEXT("PADO.NPC", "ContextUnavailable", "현재 구매할 수 없습니다.");
	else if (bBusy) Reason = NSLOCTEXT("PADO.NPC", "ContextWaiting", "거래 처리 중…");
	else if (Model->bNeedsRefresh) Reason = UPDTradeViewModel::Text(TEXT("Status.RefreshRequired"));
	else if (!bPricesKnown || (!Model->OnNativeRequest.IsBound() && !Model->OnRequest.IsBound())) Reason = UPDTradeViewModel::Text(TEXT("Status.BackendPending"));
	else if (Item->UnitPrice > Model->Snapshot.Credits) Reason = NSLOCTEXT("PADO.NPC", "ContextInsufficientCredits", "크레딧이 부족합니다.");
	else if (Item->AvailableQuantity <= 0) Reason = NSLOCTEXT("PADO.NPC", "ContextNoQuantity", "구매 가능한 수량이 없습니다.");
	Text(TEXT("ContextReason"), Reason);
	PositionOfferPreview();
}

void UPDNPCTradePage::PositionOfferPreview()
{
	UWidget* Card = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradePopover"));
	const UWidget* Canvas = PDNPCDesigner::FindWidget(&Screen(), TEXT("CompositionCanvas"));
	const UWidget* Catalog = PDNPCDesigner::FindWidget(&Screen(), TEXT("ScreenSize"));
	const UWidget* Tile = PreviewOfferTile.Get();
	auto* PopoverSlot = Card ? Cast<UCanvasPanelSlot>(Card->Slot) : nullptr;
	if (!Card || !Card->IsVisible() || !PopoverSlot || !Canvas || !Catalog || !Tile) return;
	const FGeometry& Space = Canvas->GetCachedGeometry();
	if (Space.GetLocalSize().IsNearlyZero()) return;
	Card->ForceLayoutPrepass();
	const FVector2D Size = Card->GetDesiredSize();
	const FVector2D CatalogStart = Space.AbsoluteToLocal(Catalog->GetCachedGeometry().GetAbsolutePosition());
	const FVector2D TileStart = Space.AbsoluteToLocal(Tile->GetCachedGeometry().GetAbsolutePosition());
	const auto* GapTemplate = Cast<USpacer>(PDNPCDesigner::FindWidget(&Screen(), TEXT("TradePopoverGap")));
	const float Gap = GapTemplate ? GapTemplate->GetSize().X : 0.f;
	// Width, height and gap are authored in the WBP. Only attachment and edge-clamping are behavioral.
	const FVector2D Position(FMath::Clamp(CatalogStart.X - Size.X - Gap, Gap, FMath::Max(Gap, Space.GetLocalSize().X - Size.X - Gap)),
		FMath::Clamp(TileStart.Y, Gap, FMath::Max(Gap, Space.GetLocalSize().Y - Size.Y - Gap)));
	PopoverSlot->SetPosition(Position);
}

void UPDNPCTradePage::UpdateOfferPreviewHover()
{
	if (PreviewOfferId.IsNone()) return;
	PositionOfferPreview();
	if (bOfferPinned || !FSlateApplication::IsInitialized()) return;
	const UPDTradeItemButton* Tile = PreviewOfferTile.Get();
	const UWidget* Card = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradePopover"));
	const FVector2D CursorPosition = FSlateApplication::Get().GetCursorPos();
	const bool bInside = bOfferPreviewFromFocus ? Tile && Tile->HasAnyUserFocus()
		: (Tile && Tile->GetCachedGeometry().IsUnderLocation(CursorPosition)) || (Card && Card->GetCachedGeometry().IsUnderLocation(CursorPosition));
	if (bInside) PreviewLeaveTime = 0.;
	else if (PreviewLeaveTime == 0.) PreviewLeaveTime = FPlatformTime::Seconds();
	else if (FPlatformTime::Seconds() - PreviewLeaveTime > .15) DismissOfferPreview();
}

void UPDNPCTradePage::OnPreviewMouseButtonDown(const FPointerEvent& Event)
{
	if (!PDNPCDesigner::FindWidget(&Screen(), TEXT("TradeCombinedBody")) && bOfferPinned && Event.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		const UWidget* Card = PDNPCDesigner::FindWidget(&Screen(), TEXT("TradePopover"));
		if (!Card || !Card->GetCachedGeometry().IsUnderLocation(Event.GetScreenSpacePosition())) DismissOfferPreview();
	}
}
