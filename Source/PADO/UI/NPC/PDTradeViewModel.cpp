#include "UI/NPC/PDTradeViewModel.h"
#include "UI/Common/PDQuantityRules.h"

#include "Containers/Ticker.h"

FText UPDTradeViewModel::DescribeQuantity(const FPDTradeItem* Offer, int32 Quantity)
{
	return Offer && Offer->UnitsPerPurchase > 1
		? FText::Format(NSLOCTEXT("PADO.NPC", "AmmoPurchaseQuantity", "{0}묶음 · {1}발"),
			FText::AsNumber(Quantity), FText::AsNumber(int64(Quantity) * Offer->UnitsPerPurchase))
		: FText::Format(NSLOCTEXT("PADO.NPC", "PurchaseQuantity", "{0}개"), FText::AsNumber(Quantity));
}

FText UPDTradeViewModel::DescribeCount(const FPDTradeItem* Offer, int32 Quantity)
{
	return Offer && Offer->UnitsPerPurchase > 1
		? FText::Format(NSLOCTEXT("PADO.NPC", "BundleCount", "{0}묶음"), FText::AsNumber(Quantity))
		: DescribeQuantity(nullptr, Quantity);
}

FText UPDTradeViewModel::Text(const TCHAR* Key)
{
	return FText::FromStringTable(TEXT("/Game/PADO/UI/Localization/ST_NPCTrade.ST_NPCTrade"), Key,
		EStringTableLoadingPolicy::FindOrFullyLoad);
}

bool UPDTradeViewModel::IsValidSnapshot(const FPDTradeSnapshot& Value)
{
	if (Value.ShopId.IsNone() || Value.Revision < 0 || Value.Credits < 0) return false;
	const auto ValidateItems = [](const TArray<FPDTradeItem>& Items)
	{
		TSet<FName> Ids;
		for (const auto& Item : Items)
		{
			if (Item.EntryId.IsNone() || Item.ItemId.IsNone() || Item.UnitPrice < 0 ||
				Item.AvailableQuantity < 0 || Item.UnitsPerPurchase < 1 || Ids.Contains(Item.EntryId)) return false;
			Ids.Add(Item.EntryId);
		}
		return true;
	};
	return ValidateItems(Value.Offers) && ValidateItems(Value.SellableStacks);
}

const FPDTradeItem* UPDTradeViewModel::FindOffer(FName EntryId) const
{
	return Snapshot.Offers.FindByPredicate([EntryId](const auto& Item) { return Item.EntryId == EntryId; });
}

const FPDTradeItem* UPDTradeViewModel::FindStack(FName EntryId) const
{
	return Snapshot.SellableStacks.FindByPredicate([EntryId](const auto& Item) { return Item.EntryId == EntryId; });
}

void UPDTradeViewModel::NotifyState()
{
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Snapshot);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Mode);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(SelectedOfferId);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(BuyQuantity);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(SellLines);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(bBusy);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(bSnapshotKnown);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(bNeedsRefresh);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(StatusText);
	UE_MVVM_SET_PROPERTY_VALUE(PresentationRevision, PresentationRevision == MAX_int32 ? 0 : PresentationRevision + 1);
}

bool UPDTradeViewModel::Reject(const TCHAR* Key)
{
	StatusText = Text(Key);
	NotifyState();
	return false;
}

bool UPDTradeViewModel::SetSnapshot(const FPDTradeSnapshot& NewSnapshot)
{
	if (bBusy) return false;
	if (!IsValidSnapshot(NewSnapshot)) return Reject(TEXT("Status.InvalidData"));
	if (bSnapshotKnown && Snapshot.ShopId == NewSnapshot.ShopId && NewSnapshot.Revision < Snapshot.Revision) return false;
	if (!bSnapshotKnown || Snapshot.ShopId != NewSnapshot.ShopId)
	{
		SelectedOfferId = NAME_None;
		BuyQuantity = 1;
		SellLines.Reset();
		Mode = EPDTradeMode::Buy;
	}
	Snapshot = NewSnapshot;
	bSnapshotKnown = true;
	bNeedsRefresh = false;
	StatusText = FText::GetEmpty();
	ReconcileDraft();
	NotifyState();
	return true;
}

void UPDTradeViewModel::ReconcileDraft()
{
	if (!FindOffer(SelectedOfferId))
	{
		SelectedOfferId = Snapshot.Offers.IsEmpty() ? NAME_None : Snapshot.Offers[0].EntryId;
	}
	BuyQuantity = FPDQuantityRange(FMath::Max(1, GetMaxBuyQuantity())).Clamp(BuyQuantity);
	for (int32 Index = SellLines.Num() - 1; Index >= 0; --Index)
	{
		const auto* Stack = FindStack(SellLines[Index].EntryId);
		if (!Stack || !Stack->bCanTrade || Stack->AvailableQuantity <= 0) SellLines.RemoveAt(Index);
		else SellLines[Index].Quantity = FMath::Min(SellLines[Index].Quantity, Stack->AvailableQuantity);
	}
}

bool UPDTradeViewModel::SetMode(EPDTradeMode NewMode)
{
	if (bBusy || (NewMode != EPDTradeMode::Buy && NewMode != EPDTradeMode::Sell)) return false;
	Mode = NewMode;
	StatusText = FText::GetEmpty();
	NotifyState();
	return true;
}

bool UPDTradeViewModel::SelectOffer(FName EntryId)
{
	if (bBusy || !FindOffer(EntryId)) return false;
	SelectedOfferId = EntryId;
	BuyQuantity = 1;
	StatusText = FText::GetEmpty();
	NotifyState();
	return true;
}

void UPDTradeViewModel::ClearSelectedOffer()
{
	if (bBusy || SelectedOfferId.IsNone()) return;
	SelectedOfferId = NAME_None;
	BuyQuantity = 1;
	NotifyState();
}

int32 UPDTradeViewModel::GetMaxBuyQuantity() const
{
	const auto* Offer = FindOffer(SelectedOfferId);
	if (!bSnapshotKnown || !Offer || !Offer->bCanTrade) return 0;
	const int64 Affordable = Offer->UnitPrice > 0 ? Snapshot.Credits / Offer->UnitPrice : MAX_int32;
	return static_cast<int32>(FMath::Min<int64>(Offer->AvailableQuantity, Affordable));
}

bool UPDTradeViewModel::SetBuyQuantity(int32 Quantity)
{
	if (bBusy) return false;
	if (!FPDQuantityRange(GetMaxBuyQuantity()).Contains(Quantity)) return Reject(TEXT("Status.QuantityUnavailable"));
	BuyQuantity = Quantity;
	StatusText = FText::GetEmpty();
	NotifyState();
	return true;
}

bool UPDTradeViewModel::AddSellItem(FName StackId, int32 Quantity)
{
	if (bBusy || !bSnapshotKnown) return false;
	const auto* Stack = FindStack(StackId);
	if (!Stack || !Stack->bCanTrade) return Reject(TEXT("Status.NotSellable"));
	if (Quantity < 1) return Reject(TEXT("Status.QuantityUnavailable"));
	if (auto* Line = SellLines.FindByPredicate([StackId](const auto& Entry) { return Entry.EntryId == StackId; }))
	{
		if (Quantity > Stack->AvailableQuantity - Line->Quantity) return Reject(TEXT("Status.QuantityUnavailable"));
		Line->Quantity += Quantity;
	}
	else
	{
		if (Quantity > Stack->AvailableQuantity) return Reject(TEXT("Status.QuantityUnavailable"));
		if (SellLines.Num() >= SellSlotCount) return Reject(TEXT("Status.SlotsFull"));
		FPDTradeLine NewLine;
		NewLine.EntryId = StackId;
		NewLine.Quantity = Quantity;
		SellLines.Add(NewLine);
	}
	StatusText = FText::GetEmpty();
	NotifyState();
	return true;
}

bool UPDTradeViewModel::SetSellQuantity(FName StackId, int32 Quantity)
{
	if (bBusy) return false;
	const auto* Stack = FindStack(StackId);
	auto* Line = SellLines.FindByPredicate([StackId](const auto& Entry) { return Entry.EntryId == StackId; });
	if (!Line || !Stack || !Stack->bCanTrade || !FPDQuantityRange(Stack->AvailableQuantity).Contains(Quantity))
		return Reject(TEXT("Status.QuantityUnavailable"));
	Line->Quantity = Quantity;
	StatusText = FText::GetEmpty();
	NotifyState();
	return true;
}

bool UPDTradeViewModel::RemoveSellItem(FName StackId)
{
	if (bBusy) return false;
	if (!SellLines.RemoveAll([StackId](const auto& Line) { return Line.EntryId == StackId; })) return false;
	StatusText = FText::GetEmpty();
	NotifyState();
	return true;
}

void UPDTradeViewModel::ResetDraft()
{
	if (bBusy) return;
	BuyQuantity = 1;
	SellLines.Reset();
	StatusText = FText::GetEmpty();
	NotifyState();
}

bool UPDTradeViewModel::GetTotalPrice(int64& Total) const
{
	Total = 0;
	if (!bSnapshotKnown) return false;
	if (Mode == EPDTradeMode::Buy)
	{
		const auto* Offer = FindOffer(SelectedOfferId);
		if (!Offer || BuyQuantity < 1) return false;
		Total = static_cast<int64>(Offer->UnitPrice) * BuyQuantity;
		return true;
	}
	for (const auto& Line : SellLines)
	{
		const auto* Stack = FindStack(Line.EntryId);
		if (!Stack || !Stack->bCanTrade || Line.Quantity < 1 || Line.Quantity > Stack->AvailableQuantity) return false;
		const int64 Subtotal = static_cast<int64>(Stack->UnitPrice) * Line.Quantity;
		if (Subtotal > MAX_int64 - Total) return false;
		Total += Subtotal;
	}
	return true;
}

bool UPDTradeViewModel::CanConfirm() const
{
	if (bBusy || !bSnapshotKnown || bNeedsRefresh || Snapshot.bPreviewOnly || (!OnNativeRequest.IsBound() && !OnRequest.IsBound())) return false;
	int64 Total;
	if (!GetTotalPrice(Total)) return false;
	if (Mode == EPDTradeMode::Buy) return BuyQuantity >= 1 && BuyQuantity <= GetMaxBuyQuantity();
	return !SellLines.IsEmpty() && SellLines.Num() <= SellSlotCount && Total <= MAX_int64 - Snapshot.Credits;
}

bool UPDTradeViewModel::ConfirmTrade()
{
	if (bBusy) return false;
	if (!OnNativeRequest.IsBound() && !OnRequest.IsBound()) return Reject(TEXT("Status.BackendPending"));
	if (!CanConfirm()) return Reject(bNeedsRefresh ? TEXT("Status.RefreshRequired") : TEXT("Status.QuantityUnavailable"));
	FPDTradeRequest Request;
	Request.RequestId = FGuid::NewGuid();
	Request.ShopId = Snapshot.ShopId;
	Request.SnapshotRevision = Snapshot.Revision;
	Request.Mode = Mode;
	if (Mode == EPDTradeMode::Buy)
	{
		FPDTradeLine Line;
		Line.EntryId = SelectedOfferId;
		Line.Quantity = BuyQuantity;
		Request.Lines.Add(Line);
	}
	else Request.Lines = SellLines;
	PendingId = Request.RequestId;
	PendingRevision = Snapshot.Revision;
	bBusy = true;
	StatusText = Text(TEXT("Status.Processing"));
	TimeoutHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		HandleTimeout();
		return false;
	}), RequestTimeoutSeconds);
	NotifyState();
	if (PendingId != Request.RequestId) return false;
	// Choose one route to prevent accidental duplicate purchases when both are bound.
	if (OnNativeRequest.IsBound()) OnNativeRequest.Broadcast(Request);
	else OnRequest.Broadcast(Request);
	return true;
}

bool UPDTradeViewModel::CompleteRequest(FGuid RequestId, bool bSuccess, FText Message, const FPDTradeSnapshot& NewSnapshot)
{
	if (!bBusy || !RequestId.IsValid() || RequestId != PendingId) return false;
	const bool bValidResult = !bSuccess || (IsValidSnapshot(NewSnapshot) && NewSnapshot.ShopId == Snapshot.ShopId && NewSnapshot.Revision > PendingRevision);
	StopTimeout();
	PendingId.Invalidate();
	bBusy = false;
	if (!bValidResult)
	{
		bNeedsRefresh = true;
		return Reject(TEXT("Status.InvalidData"));
	}
	if (bSuccess)
	{
		Snapshot = NewSnapshot;
		BuyQuantity = 1;
		SellLines.Reset();
		ReconcileDraft();
	}
	StatusText = Message.IsEmpty() ? Text(bSuccess ? TEXT("Status.Complete") : TEXT("Status.Failed")) : Message;
	NotifyState();
	return true;
}

void UPDTradeViewModel::StopTimeout()
{
	if (TimeoutHandle.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(TimeoutHandle);
	TimeoutHandle.Reset();
}

void UPDTradeViewModel::HandleTimeout()
{
	TimeoutHandle.Reset();
	PendingId.Invalidate();
	bBusy = false;
	bNeedsRefresh = true;
	StatusText = Text(TEXT("Status.Timeout"));
	NotifyState();
}

bool UPDTradeViewModel::ClearShop()
{
	if (bBusy) return false;
	Snapshot = FPDTradeSnapshot();
	SelectedOfferId = NAME_None;
	BuyQuantity = 1;
	SellLines.Reset();
	bSnapshotKnown = false;
	bNeedsRefresh = false;
	Mode = EPDTradeMode::Buy;
	StatusText = FText::GetEmpty();
	NotifyState();
	return true;
}

void UPDTradeViewModel::OnViewModelDeinitialized()
{
	StopTimeout();
	PendingId.Invalidate();
	bBusy = false;
	ClearShop();
	OnRequest.Clear();
	OnNativeRequest.Clear();
}

void UPDTradeViewModel::OnPlayerControllerChanged(APlayerController*)
{
	// The UI cache outlives worlds; a former NPC context must not survive travel.
	StopTimeout();
	PendingId.Invalidate();
	bBusy = false;
	ClearShop();
}
