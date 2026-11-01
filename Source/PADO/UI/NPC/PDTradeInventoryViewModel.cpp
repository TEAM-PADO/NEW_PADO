// Copyright PADO. All Rights Reserved.

#include "UI/NPC/PDTradeInventoryViewModel.h"

#include "GameFramework/Pawn.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "UI/Inventory/PDInventoryUICommands.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/NPC/PDTradeViewModel.h"

void UPDTradeInventoryViewModel::Open(APawn* OwningPawn)
{
	++DragSession;
	Pawn = OwningPawn;
	bActive = true;
	BindTrade();
	BindInventory();
}

void UPDTradeInventoryViewModel::Close()
{
	++DragSession;
	bActive = false;
	UnbindInventory();
	UnbindTrade();
}

void UPDTradeInventoryViewModel::BeginDestroy()
{
	Close();
	Super::BeginDestroy();
}

UWorld* UPDTradeInventoryViewModel::GetWorld() const
{
	if (const UPDInventoryComponent* Source = Inventory.Get()) return Source->GetWorld();
	return Pawn.IsValid() ? Pawn->GetWorld() : nullptr;
}

void UPDTradeInventoryViewModel::SetInventory(UPDInventoryComponent* InInventory)
{
	InventoryOverride = InInventory;
	BindInventory();
}

void UPDTradeInventoryViewModel::SetCommands(UPDInventoryCommandComponent* InCommands)
{
	CommandsOverride = InCommands;
}

void UPDTradeInventoryViewModel::BindInventory()
{
	UnbindInventory();
	UPDInventoryComponent* Next = InventoryOverride.IsValid() ? InventoryOverride.Get() : UPDInventoryComponent::FindForPawn(Pawn.Get());
	if (Inventory.Get() != Next) { StashPage = 0; ++DragSession; }
	Inventory = Next;
	if (bActive && Next) Next->OnInventoryChanged.AddUniqueDynamic(this, &ThisClass::HandleInventoryChanged);
	HandleInventoryChanged();
}

void UPDTradeInventoryViewModel::UnbindInventory()
{
	if (UPDInventoryComponent* Source = Inventory.Get())
		Source->OnInventoryChanged.RemoveDynamic(this, &ThisClass::HandleInventoryChanged);
}

void UPDTradeInventoryViewModel::SetTradeViewModel(UPDTradeViewModel* InModel)
{
	UnbindTrade();
	TradeModel = InModel;
	BindTrade();
	if (UpdateReserved()) Refresh();
	UpdateSelection();
}

void UPDTradeInventoryViewModel::BindTrade()
{
	UnbindTrade();
	if (bActive && TradeModel.IsValid())
		TradeModel->AddFieldValueChangedDelegate(UPDTradeViewModel::FFieldNotificationClassDescriptor::PresentationRevision,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleTradeChanged));
}

void UPDTradeInventoryViewModel::UnbindTrade()
{
	if (UPDTradeViewModel* Model = TradeModel.Get()) Model->RemoveAllFieldValueChangedDelegates(this);
}

void UPDTradeInventoryViewModel::SetDirectSelectionMode(const bool bEnabled)
{
	if (bDirectSelection == bEnabled) return;
	bDirectSelection = bEnabled;
	if (UpdateReserved()) Refresh();
	UpdateSelection();
}

void UPDTradeInventoryViewModel::HandleInventoryChanged()
{
	if (bRefreshingInventory) return;
	TGuardValue<bool> Guard(bRefreshingInventory, true);
	// Service snapshots may synchronously change the sale draft. Project only its final state.
	if (const UPDInventoryComponent* Source = Inventory.Get()) OnInventoryChanged.Broadcast(*Source);
	UpdateReserved();
	Refresh();
	UpdateSelection();
}

void UPDTradeInventoryViewModel::HandleTradeChanged(UObject*, UE::FieldNotification::FFieldId)
{
	if (bRefreshingInventory) return;
	if (UpdateReserved()) Refresh();
	UpdateSelection();
}

bool UPDTradeInventoryViewModel::UpdateReserved()
{
	TMap<int32, int32> NextBag, NextStash;
	const UPDInventoryComponent* Source = Inventory.Get();
	const UPDTradeViewModel* Model = TradeModel.Get();
	if (Source && Model && Model->bSnapshotKnown && !bDirectSelection)
	{
		const auto Collect = [Model](const TArray<FPDItemContainerEntry>& Entries, const bool bStash, TMap<int32, int32>& Out)
		{
			for (const FPDItemContainerEntry& Entry : Entries)
			{
				const FName Id = PDInventoryViewData::MakeStackId(Entry.Item, Entry.SlotIndex, bStash);
				if (const FPDTradeLine* Line = Model->SellLines.FindByPredicate([Id](const FPDTradeLine& Candidate) { return Candidate.EntryId == Id; }))
					Out.Add(Entry.SlotIndex, Line->Quantity);
			}
		};
		Collect(Source->GetContainer().GetEntries(), false, NextBag);
		Collect(Source->GetStash().GetEntries(), true, NextStash);
	}
	if (NextBag.OrderIndependentCompareEqual(ReservedBag) && NextStash.OrderIndependentCompareEqual(ReservedStash)) return false;
	ReservedBag = MoveTemp(NextBag);
	ReservedStash = MoveTemp(NextStash);
	return true;
}

void UPDTradeInventoryViewModel::UpdateSelection()
{
	int32 NextBag = INDEX_NONE, NextStash = INDEX_NONE;
	const UPDTradeViewModel* Model = TradeModel.Get();
	if (bDirectSelection && Model && Model->Mode == EPDTradeMode::Sell && Model->SellLines.Num() == 1)
	{
		EPDTradeDragSource Area;
		int32 SourceSlot;
		if (FindStack(Model->SellLines[0].EntryId, Area, SourceSlot))
			(Area == EPDTradeDragSource::Stash ? NextStash : NextBag) = SourceSlot;
	}
	const bool bChanged = NextBag != SelectedBagSlot || NextStash != SelectedStashSlot;
	UE_MVVM_SET_PROPERTY_VALUE(SelectedBagSlot, NextBag);
	UE_MVVM_SET_PROPERTY_VALUE(SelectedStashSlot, NextStash);
	if (bChanged) OnSelectionChanged.Broadcast();
}

void UPDTradeInventoryViewModel::Refresh(const bool bStashOnly)
{
	const UPDInventoryComponent* Source = Inventory.Get();
	ViewData.bReady = Source != nullptr;
	if (Source)
	{
		if (!bStashOnly)
		{
			const int32 BaseCount = Source->GetBaseSlotCapacity();
			ViewData.Bag = PDInventoryViewData::MakeCarriedRange(*Source, 0,
				BaseCount > 0 ? BaseCount + Source->GetBackpackSlotCapacity() : 0, &ReservedBag);
			ViewData.BagTitle = PDInventoryUI::MakeBagTitle(*Source);
		}
		const int32 PageSize = FMath::Max(GetDefault<UPDInventoryUISettings>()->StashPageSize, 1);
		ViewData.StashPageCount = PDInventoryViewData::GetPageCount(Source->GetStashSlotCapacity(), PageSize);
		StashPage = FMath::Clamp(StashPage, 0, ViewData.StashPageCount - 1);
		int32 First, Count;
		PDInventoryViewData::GetPageRange(Source->GetStashSlotCapacity(), PageSize, StashPage, First, Count);
		ViewData.Stash = PDInventoryViewData::MakeRange(Source->GetStash(), EPDInventoryLocation::Stash, First, Count, &ReservedStash);
		ViewData.StashTitle = FText::Format(PDInventoryUI::GetText(TEXT("Stash.TradeTitle")),
			FText::Format(PDInventoryUI::GetText(TEXT("Format.Slots")), FText::AsNumber(Source->GetStash().GetUsedSlotCount()), FText::AsNumber(Source->GetStashSlotCapacity())));
	}
	else
	{
		ViewData = FPDTradeInventoryViewData();
		ViewData.Bag.SlotCount = ViewData.Stash.SlotCount = 1;
		ViewData.Stash.Location = EPDInventoryLocation::Stash;
		ViewData.BagTitle = PDInventoryUI::GetText(TEXT("Bag.Loading"));
		StashPage = 0;
	}
	ViewData.StashPage = StashPage;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ViewData);
	OnDataChanged.Broadcast(bStashOnly);
}

bool UPDTradeInventoryViewModel::SetStashPage(const int32 Page)
{
	const int32 Next = FMath::Clamp(Page, 0, ViewData.StashPageCount - 1);
	if (Next == StashPage) return false;
	StashPage = Next;
	Refresh(true);
	return true;
}

const FPDItemContainerEntry* UPDTradeInventoryViewModel::FindEntry(const EPDTradeDragSource Area, const int32 SlotIndex) const
{
	const UPDInventoryComponent* Source = Inventory.Get();
	if (!Source || SlotIndex < 0 || (Area != EPDTradeDragSource::Inventory && Area != EPDTradeDragSource::Stash)) return nullptr;
	const auto& Entries = Area == EPDTradeDragSource::Stash ? Source->GetStash().GetEntries() : Source->GetContainer().GetEntries();
	return Entries.FindByPredicate([SlotIndex](const FPDItemContainerEntry& Entry) { return Entry.SlotIndex == SlotIndex; });
}

bool UPDTradeInventoryViewModel::FindStack(const FName StackId, EPDTradeDragSource& OutArea, int32& OutSlot) const
{
	const UPDInventoryComponent* Source = Inventory.Get();
	if (!Source || StackId.IsNone()) return false;
	for (const bool bStash : {false, true})
	{
		for (const FPDItemContainerEntry& Entry : bStash ? Source->GetStash().GetEntries() : Source->GetContainer().GetEntries())
		{
			if (PDInventoryViewData::MakeStackId(Entry.Item, Entry.SlotIndex, bStash) != StackId) continue;
			OutArea = bStash ? EPDTradeDragSource::Stash : EPDTradeDragSource::Inventory;
			OutSlot = Entry.SlotIndex;
			return true;
		}
	}
	return false;
}

bool UPDTradeInventoryViewModel::CaptureDrag(const EPDTradeDragSource Area, const int32 Slot,
	FPDItemInstance& OutItem, uint64& OutSession) const
{
	const auto* Entry = bActive ? FindEntry(Area, Slot) : nullptr;
	if (!Entry) return false;
	OutItem = Entry->Item;
	OutSession = DragSession;
	return true;
}

bool UPDTradeInventoryViewModel::IsDragCurrent(const EPDTradeDragSource Area, const int32 Slot,
	const FPDItemInstance& Expected, const uint64 Session) const
{
	const auto* Entry = bActive && Session == DragSession ? FindEntry(Area, Slot) : nullptr;
	return Entry && Entry->Item == Expected;
}

bool UPDTradeInventoryViewModel::SubmitDragMove(const EPDTradeDragSource Area, const int32 Slot,
	const FPDItemInstance& Expected, const uint64 Session, const EPDTradeDragSource TargetArea, const int32 TargetSlot)
{
	return IsDragCurrent(Area, Slot, Expected, Session) && SubmitMove(Area, Slot, TargetArea, TargetSlot);
}

bool UPDTradeInventoryViewModel::SubmitMove(const EPDTradeDragSource SourceArea, const int32 SourceSlot,
	const EPDTradeDragSource TargetArea, const int32 TargetSlot)
{
	if (!bActive || TargetSlot < 0 || (TargetArea != EPDTradeDragSource::Inventory && TargetArea != EPDTradeDragSource::Stash)) return false;
	const FPDItemContainerEntry* Source = FindEntry(SourceArea, SourceSlot);
	if (!Source) return false;
	if (SourceArea == TargetArea && SourceSlot == TargetSlot) return true;
	UPDInventoryCommandComponent* Sender = CommandsOverride.IsValid() ? CommandsOverride.Get() : UPDInventoryCommandComponent::FindForPawn(Pawn.Get());
	if (!Sender) return false;
	const FPDItemContainerEntry* Occupant = FindEntry(TargetArea, TargetSlot);
	const bool bMerge = Occupant && PDInventoryUI::CanMergeStacks(this, Source->Item, Occupant->Item);
	const bool bSourceStash = SourceArea == EPDTradeDragSource::Stash;
	const bool bTargetStash = TargetArea == EPDTradeDragSource::Stash;
	// SourceItem is real inventory data, never the reduced quantity on a sale-preview tile.
	const FPDInventoryCommand Command = bSourceStash == bTargetStash
		? PDInventoryUICommands::MakeSlotMoveCommand(Source->Item, SourceSlot, Occupant ? &Occupant->Item : nullptr, TargetSlot, bSourceStash, bMerge)
		: PDInventoryUICommands::MakeStashTransferCommand(Source->Item, SourceSlot, TargetSlot, bSourceStash);
	Sender->SubmitCommand(Command);
	return true;
}
