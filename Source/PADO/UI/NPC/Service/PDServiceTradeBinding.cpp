#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/PDServicePurchaseRules.h"
#include "NPC/PDServiceNPC.h"
#include "GameFramework/PlayerController.h"
#include "UI/Common/PDUIAudio.h"
#include "UI/PDUISettings.h"
#include "GameFramework/PlayerState.h"
#include "Engine/LocalPlayer.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/PDUISubsystem.h"

bool UPDServiceTradeBinding::Initialize(APDServiceNPC* InNPC, APlayerController* Controller, UPDTradeViewModel* InModel)
{
	NPC = InNPC;
	Model = InModel;
	Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
	ULocalPlayer* Player = Controller ? Controller->GetLocalPlayer() : nullptr;
	Requests = Player ? Player->GetSubsystem<UPDServiceRequestSubsystem>() : nullptr;
	if (!NPC.IsValid() || !Model.IsValid() || !Service.IsValid() || !Requests.IsValid()) return false;
	// Preserve monotonic revisions when the shop's model is reused.
	SnapshotRevision = Model->bSnapshotKnown ? Model->Snapshot.Revision : 0;
	Model->OnNativeRequest.AddUObject(this, &ThisClass::Submit);
	Requests->OnServiceRequestComplete.AddUniqueDynamic(this, &ThisClass::HandleResult);
	// PlayerState/inventory may replicate after the NPC session. Do not depend on Slate painting to retry initialization.
	RefreshTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		Refresh();
		return true;
	}), 0.1f);
	Refresh();
	return true;
}

void UPDServiceTradeBinding::Shutdown()
{
	if (RefreshTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(RefreshTicker);
	RefreshTicker.Reset();
	if (Model.IsValid())
	{
		Model->OnNativeRequest.RemoveAll(this);
		if (PendingTrade.IsValid()) Model->CompleteRequest(PendingTrade, false, UPDServiceViewModel::Text(TEXT("Client.TimedOut")), FPDTradeSnapshot());
	}
	if (Requests.IsValid()) Requests->OnServiceRequestComplete.RemoveDynamic(this, &ThisClass::HandleResult);
	PendingTrade.Invalidate();
}

UPDInventoryComponent* UPDServiceTradeBinding::GetInventory() const
{
	const APlayerController* Controller = Service.IsValid() ? Cast<APlayerController>(Service->GetOwner()) : nullptr;
	return Controller && Controller->PlayerState ? Controller->PlayerState->FindComponentByClass<UPDInventoryComponent>() : nullptr;
}

bool UPDServiceTradeBinding::IsUnlocked(const FPDServiceItemData& Row) const
{
	return Service.IsValid() && Service->IsServiceItemUnlocked(Row);
}

FPDTradeSnapshot UPDServiceTradeBinding::MakeSnapshot()
{
	FPDTradeSnapshot Snapshot;
	UPDInventoryComponent* Inventory = GetInventory();
	const UDataTable* Table = Service.IsValid() ? Service->GetServiceItems() : nullptr;
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	if (!NPC.IsValid() || !Table || !Catalog) return Snapshot;
	const FString Role = StaticEnum<EPDServiceNPCRole>()->GetNameStringByValue(static_cast<int64>(NPC->GetServiceRole()));
	Snapshot.ShopId = FName(*(TEXT("Service.") + Role));
	Snapshot.ShopName = NPC->GetNameTag();
	Snapshot.Revision = ++SnapshotRevision;
	Snapshot.Credits = Service->GetRuntimeState().Money;
	// Purchase details use these stacks to show the player's owned quantity.
	for (const bool bStash : {false, true})
		for (const auto& Entry : bStash ? Inventory->GetStash().GetEntries() : Inventory->GetContainer().GetEntries())
		{
			auto& Stack = Snapshot.SellableStacks.AddDefaulted_GetRef();
			Stack.EntryId = PDInventoryViewData::MakeStackId(Entry.Item, Entry.SlotIndex, bStash);
			Stack.ItemId = Entry.Item.ItemId.GetTagName();
			Stack.AvailableQuantity = FMath::Max(Entry.Item.Quantity, 1);
			Stack.bCanTrade = false;
		}
	const APlayerController* Controller = Cast<APlayerController>(Service->GetOwner());
	const UPDInventoryCommandComponent* Commands = Controller ? Controller->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr;
	const bool bLocked = !Commands || Commands->IsStationServiceLocked();
	// Row order is the Items.csv catalog order (caliber, then basic/advanced/AP; gear by tier).
	const TArray<FName> Names = Table->GetRowNames();
	for (const FName Name : Names)
	{
		const FPDServiceItemData* Row = Table->FindRow<FPDServiceItemData>(Name, TEXT("Service UI"), false);
		if (!Row) continue;
		const UPDItemDefinition* Definition = Catalog->FindDefinition(Row->ItemId);
		if (!Row->bBuyable || Row->BuyPrice <= 0 || !Definition) continue;
		const auto Purchase = FPDServicePurchaseUnit::Resolve(*Catalog, *Row);
		if (!Purchase.IsValid()) continue;
		FPDTradeItem& Offer = Snapshot.Offers.AddDefaulted_GetRef();
		Offer.EntryId = Row->ItemId.GetTagName();
		Offer.ItemId = Offer.EntryId;
		Offer.DisplayName = Definition->DisplayName;
		Offer.Description = PDItemPresentation::MakeTooltip(NPC.Get(), FPDItemInstance::MakeNew(Row->ItemId, 1)).Description;
		Offer.Category = PDItemPresentation::MakeCategory(Definition);
		Offer.Icon = Definition->Icon;
		Offer.UnitsPerPurchase = Purchase.Items;
		Offer.UnitPrice = Purchase.Price;
		Offer.ShopTab = Row->ShopTab;
		Offer.AvailableQuantity = Purchase.Maximum;
		Offer.bLocked = !IsUnlocked(*Row);
		Offer.bAffordable = Purchase.IsValid() && Purchase.Price <= Snapshot.Credits;
		Offer.bCanTrade = !bLocked && !Offer.bLocked && Purchase.IsValid();
	}
	// Keep the catalog order within each group. Credit changes must not move offers.
	Snapshot.Offers.StableSort([](const FPDTradeItem& A, const FPDTradeItem& B) { return !A.bLocked && B.bLocked; });
	return Snapshot;
}

bool UPDServiceTradeBinding::Refresh()
{
	if (!Service.IsValid() || !Model.IsValid() || !NPC.IsValid()) return false;
	CompleteIfReady();
	UPDInventoryComponent* Inventory = GetInventory();
	if (!Inventory || Model->bBusy || !Service->GetServiceItems()) return true;
	const int64 Progress = Service->GetRuntimeState().Revision;
	const APlayerController* Controller = Cast<APlayerController>(Service->GetOwner());
	const UPDInventoryCommandComponent* Commands = Controller ? Controller->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr;
	const bool bLocked = !Commands || Commands->IsStationServiceLocked();
	const auto Availability=Service->GetServiceAvailability(NPC->GetDataHandle().RowName);
	if (LastInventoryRevision == Inventory->GetRevision() && LastProgressRevision == Progress && bLastLocked == bLocked
		&& LastAvailability.IsSet() && LastAvailability.GetValue()==Availability) return true;
	const FPDTradeSnapshot Snapshot = MakeSnapshot();
	if (!Snapshot.ShopId.IsNone() && Model->SetSnapshot(Snapshot))
	{
		LastInventoryRevision = Inventory->GetRevision();
		LastProgressRevision = Progress;
		bLastLocked = bLocked;
		LastAvailability=Availability;
	}
	return true;
}

void UPDServiceTradeBinding::Submit(const FPDTradeRequest& Trade)
{
	if (!Requests.IsValid() || !Model.IsValid() || !Service.IsValid() || !NPC.IsValid()) return;
	if (Requests->CanRetry())
	{
		Model->CompleteRequest(Trade.RequestId, false, UPDServiceViewModel::Text(TEXT("Client.TimedOut")), FPDTradeSnapshot());
		return;
	}
	const FPDTradeItem* Offer = Trade.Mode == EPDTradeMode::Buy && Trade.Lines.Num() == 1
		? Model->FindOffer(Trade.Lines[0].EntryId) : nullptr;
	if (!Offer)
	{
		Model->CompleteRequest(Trade.RequestId, false, UPDServiceViewModel::Text(TEXT("Reject.InvalidRequest")), FPDTradeSnapshot());
		return;
	}
	FPDServiceRequest Request;
	Request.NpcId = NPC->GetDataHandle().RowName;
	Request.ViewRevision = Service->GetRuntimeState().Revision;
	Request.Service = EPDServiceType::Buy;
	Request.TargetId = FGameplayTag::RequestGameplayTag(Offer->ItemId, false);
	Request.Quantity = Trade.Lines[0].Quantity;
	PendingTrade = Trade.RequestId;
	PendingService = 0;
	bHasResult = false;
	const FPDServiceResult Receipt = Requests->RequestService(Request);
	if (PendingTrade.IsValid())
	{
		PendingService = Receipt.RequestId;
		if (Receipt.Code != EPDServiceResultCode::Pending) HandleResult(Receipt);
	}
}

void UPDServiceTradeBinding::HandleResult(const FPDServiceResult& Result)
{
	if (!PendingTrade.IsValid() || (PendingService != 0 && Result.RequestId != PendingService)) return;
	PendingResult = Result;
	bHasResult = true;
	CompleteIfReady();
}

void UPDServiceTradeBinding::CompleteIfReady()
{
	if (!bHasResult || !Model.IsValid() || !Service.IsValid()) return;
	UPDInventoryComponent* Inventory = GetInventory();
	if (PendingResult.IsSuccess() && (!Inventory || Inventory->GetRevision() < PendingResult.InventoryRevision
		|| Service->GetRuntimeState().Revision < PendingResult.NewRevision)) return;
	FPDTradeSnapshot Snapshot = MakeSnapshot();
	const FGuid CompletedTrade = PendingTrade;
	PendingTrade.Invalidate();
	bHasResult = false;
	const bool bDelivered = Model->CompleteRequest(CompletedTrade, PendingResult.IsSuccess(), UPDServiceViewModel::DescribeResult(PendingResult, this), Snapshot);
	if (bDelivered) PDUIAudio::Play(NPC.Get(), PendingResult.IsSuccess() ? EPDUIFeedbackSound::ActionSuccess : EPDUIFeedbackSound::ActionFailure);
	if (Inventory)
	{
		LastInventoryRevision = PendingResult.IsSuccess() ? Inventory->GetRevision() : -1;
		LastProgressRevision = PendingResult.IsSuccess() ? Service->GetRuntimeState().Revision : -1;
	}
}

void UPDServiceTradeBinding::Craft(FGameplayTag ItemId, bool bCoreCraft, int32 Quantity)
{
	if (!Requests.IsValid() || !Service.IsValid() || !NPC.IsValid() || Requests->CanRetry()) return;
	ULocalPlayer* Player = Requests->GetLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	UPDServiceViewModel* ViewModel = UI ? UI->FindOrCreateViewModel<UPDServiceViewModel>() : nullptr;
	FPDServiceRequest Request;
	Request.Service = bCoreCraft ? EPDServiceType::CoreCraft : EPDServiceType::Craft;
	Request.NpcId = NPC->GetDataHandle().RowName;
	Request.TargetId = ItemId;
	Request.Quantity = Quantity;
	Request.ViewRevision = Service->GetRuntimeState().Revision;
	if (ViewModel) ViewModel->Request(Request);
}

void UPDServiceTradeBinding::RequestProgress(EPDServiceType Type, FName DefinitionId)
{
	if (!Requests.IsValid() || !Service.IsValid() || !NPC.IsValid() || Requests->CanRetry()) return;
	ULocalPlayer* Player = Requests->GetLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	UPDServiceViewModel* ViewModel = UI ? UI->FindOrCreateViewModel<UPDServiceViewModel>() : nullptr;
	FPDServiceRequest Request;
	Request.Service = Type;
	Request.NpcId = NPC->GetDataHandle().RowName;
	Request.DefinitionId = DefinitionId;
	Request.ViewRevision = Service->GetRuntimeState().Revision;
	if (ViewModel) ViewModel->Request(Request);
}
