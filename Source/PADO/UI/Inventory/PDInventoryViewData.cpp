// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryViewData.h"

#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Trait/PDItemRevealHighlightTrait.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

FPDItemInstance FPDInventoryItemViewData::GetDisplayItem() const
{
	FPDItemInstance DisplayItem = SourceItem;
	DisplayItem.Quantity = VisibleQuantity;
	return DisplayItem;
}

int32 FPDInventoryGridViewData::GetDisplaySlotCount(const int32 Columns) const
{
	if (SlotCount > 0) return SlotCount;
	const int32 SafeColumns = FMath::Max(Columns, 1);
	return (FMath::DivideAndRoundUp(LastOccupiedDisplayIndex + 1, SafeColumns) + 1) * SafeColumns;
}

namespace PDInventoryViewData
{
	FPDInventoryGridViewData MakeRange(const FPDItemContainer& Container, const EPDInventoryLocation Location,
		const int32 FirstSlot, const int32 Count, const TMap<int32, int32>* ReservedQuantities)
	{
		return MakeEntries(Container.GetEntries(), Location, FirstSlot,
			Count != INDEX_NONE ? Count : Container.GetSlotCapacity(), ReservedQuantities);
	}

	FPDInventoryGridViewData MakeEntries(const TArray<FPDItemContainerEntry>& Entries, const EPDInventoryLocation Location,
		const int32 FirstSlot, const int32 Count, const TMap<int32, int32>* ReservedQuantities)
	{
		FPDInventoryGridViewData Data;
		Data.Location = Location;
		Data.FirstSlot = FirstSlot;
		Data.SlotCount = Count;
		for (const FPDItemContainerEntry& Entry : Entries)
		{
			if (Entry.SlotIndex < FirstSlot || (Count > 0 && Entry.SlotIndex - FirstSlot >= Count)) continue;
			const int32 DisplayIndex = Entry.SlotIndex - FirstSlot;
			Data.LastOccupiedDisplayIndex = FMath::Max(Data.LastOccupiedDisplayIndex, DisplayIndex);
			const int32 Reserved = ReservedQuantities ? FMath::Max(ReservedQuantities->FindRef(Entry.SlotIndex), 0) : 0;
			if (Reserved > 0 && Reserved >= FMath::Max(Entry.Item.Quantity, 1)) continue;
			FPDInventoryItemViewData& Row = Data.Items.AddDefaulted_GetRef();
			Row.SourceItem = Entry.Item;
			Row.Location = Location;
			Row.SlotIndex = Entry.SlotIndex;
			Row.DisplayIndex = DisplayIndex;
			Row.VisibleQuantity = Entry.Item.Quantity - Reserved;
		}
		return Data;
	}

	FPDInventoryGridViewData MakeCarriedRange(const UPDInventoryComponent& Inventory, const int32 FirstSlot,
		const int32 Count, const TMap<int32, int32>* ReservedQuantities)
	{
		FPDInventoryGridViewData Data = MakeRange(Inventory.GetContainer(), EPDInventoryLocation::Inventory,
			FirstSlot, Count > 0 ? Count : INDEX_NONE, ReservedQuantities);
		for (FPDInventoryItemViewData& Row : Data.Items)
		{
			Row.Quickslot = Inventory.FindQuickslotFor(Row.SourceItem.ItemId);
			Row.bHeld = Row.Quickslot != INDEX_NONE && Row.Quickslot == Inventory.GetSelectedQuickslot();
		}
		return Data;
	}

	FPDInventoryGridViewData MakeStash(const FPDItemContainer& Stash, const UObject* WorldContext, const FString& Filter)
	{
		FPDInventoryGridViewData Data = MakeRange(Stash, EPDInventoryLocation::Stash);
		if (Filter.TrimStartAndEnd().IsEmpty()) return Data;
		Data.bFiltered = true;
		Data.Items.RemoveAll([WorldContext, &Filter](const FPDInventoryItemViewData& Row)
		{
			return !PDInventoryUI::MatchesSearch(PDInventoryUI::GetDisplayName(
				PDInventoryUI::FindDefinition(WorldContext, Row.SourceItem), Row.SourceItem), Filter);
		});
		Data.Items.Sort([](const FPDInventoryItemViewData& A, const FPDInventoryItemViewData& B) { return A.SlotIndex < B.SlotIndex; });
		for (int32 Index = 0; Index < Data.Items.Num(); ++Index) Data.Items[Index].DisplayIndex = Index;
		Data.SlotCount = FMath::Max(Data.Items.Num(), 1);
		return Data;
	}

	FPDInventoryGridViewData MakeLoot(const UPDLootContainerComponent& Container, const APlayerState* Viewer, const UObject* WorldContext)
	{
		FPDInventoryGridViewData Data = MakeRange(Container.GetContainer(), EPDInventoryLocation::LootContainer);
		FGuid RevealingId;
		float Remaining = 0.0f;
		Container.GetRevealProgress(Viewer, RevealingId, Remaining);
		for (FPDInventoryItemViewData& Row : Data.Items)
		{
			Row.bUnrevealed = !Container.IsRevealedFor(Viewer, Row.SourceItem.InstanceId);
			Row.bRevealing = Row.SourceItem.InstanceId == RevealingId;
			const UPDItemDefinition* Definition = Row.bUnrevealed ? nullptr : PDInventoryUI::FindDefinition(WorldContext, Row.SourceItem);
			Row.bHighlight = Definition && Definition->FindTrait<UPDItemRevealHighlightTrait>() != nullptr;
		}
		return Data;
	}

	int32 GetPageCount(const int32 Capacity, const int32 PageSize)
	{
		return FMath::Max(FMath::DivideAndRoundUp(Capacity, FMath::Max(PageSize, 1)), 1);
	}

	void GetPageRange(const int32 Capacity, const int32 PageSize, const int32 Page, int32& OutFirstSlot, int32& OutCount)
	{
		const int32 Size = FMath::Max(PageSize, 1);
		OutFirstSlot = FMath::Clamp(Page, 0, GetPageCount(Capacity, Size) - 1) * Size;
		OutCount = FMath::Clamp(Capacity - OutFirstSlot, 1, Size);
	}

	FName MakeStackId(const FPDItemInstance& Item, const int32 SlotIndex, const bool bStash)
	{
		if (Item.InstanceId.IsValid()) return FName(*Item.InstanceId.ToString(EGuidFormats::Digits));
		return bStash ? FName(*FString::Printf(TEXT("Stash.%d"), SlotIndex))
			: FName(*FString::Printf(TEXT("Slot.%d"), SlotIndex));
	}
}
