#include "PADO/Inventory/PDItemContainer.h"

#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Definition/PDItemDefinition.h"

namespace PDItemContainer
{
	/** 무게 합의 부동소수 오차다. 0.01kg 탄 60발처럼 작은 값을 더해도 한도 경계가 흔들리지 않게 한다. */
	constexpr float WeightTolerance = 1.0e-4f;
}

FPDItemContainer::FPDItemContainer(int32 InSlotCapacity, float InMaxWeight)
	// 음수는 의미가 없으므로 제한 없음으로 본다.
	: SlotCapacity(FMath::Max(InSlotCapacity, UnlimitedSlots))
	, MaxWeight(FMath::Max(InMaxWeight, UnlimitedWeight))
{
}

const FPDItemInstance* FPDItemContainer::FindBySlot(int32 SlotIndex) const
{
	const int32 EntryIndex = FindEntryIndex(SlotIndex);
	return EntryIndex != INDEX_NONE ? &Entries[EntryIndex].Item : nullptr;
}

const FPDItemInstance* FPDItemContainer::FindByInstanceId(
	const FGuid& InstanceId,
	int32* OutSlotIndex) const
{
	for (const FPDItemContainerEntry& Entry : Entries)
	{
		if (Entry.Item.InstanceId == InstanceId)
		{
			if (OutSlotIndex)
			{
				*OutSlotIndex = Entry.SlotIndex;
			}
			return &Entry.Item;
		}
	}
	return nullptr;
}

int32 FPDItemContainer::FindFirstEmptySlot() const
{
	// 항목은 슬롯 순서로 정렬돼 있고 겹치지 않는다. 처음으로 비는 번호를 찾는다.
	int32 Candidate = 0;
	for (const FPDItemContainerEntry& Entry : Entries)
	{
		if (Entry.SlotIndex != Candidate)
		{
			break;
		}
		++Candidate;
	}
	return IsValidSlotIndex(Candidate) ? Candidate : INDEX_NONE;
}

int32 FPDItemContainer::CountByItemId(FGameplayTag ItemId) const
{
	int32 Total = 0;
	for (const FPDItemContainerEntry& Entry : Entries)
	{
		if (Entry.Item.ItemId == ItemId)
		{
			Total += Entry.Item.Quantity;
		}
	}
	return Total;
}

float FPDItemContainer::GetTotalWeight(const UPDItemCatalog& Catalog) const
{
	float Total = 0.0f;
	for (const FPDItemContainerEntry& Entry : Entries)
	{
		if (const UPDItemDefinition* Definition = Catalog.FindDefinition(Entry.Item.ItemId))
		{
			Total += Definition->Weight * Entry.Item.Quantity;
		}
	}
	return Total;
}

EPDItemContainerResult FPDItemContainer::TryAddAll(
	const FPDItemInstance& Incoming,
	const UPDItemCatalog& Catalog, const TSet<FGuid>* MergeableStacks, TArray<FGuid>* OutChangedStacks)
{
	const UPDItemDefinition* Definition = Catalog.FindDefinition(Incoming.ItemId);
	if (!Definition)
	{
		return EPDItemContainerResult::UnknownItem;
	}

	// 들어오는 묶음은 한 스택 한도보다 클 수 있다(보상 탄 100발 등). 개체 상태는 한도 안의
	// 수량으로 바꿔 검사한다. 쌓지 않는 아이템은 언제나 한 개씩 다룬다.
	if (!Incoming.InstanceId.IsValid() || Incoming.Quantity < 1 ||
		(!Definition->SupportsStacking() && Incoming.Quantity != 1) ||
		FindByInstanceId(Incoming.InstanceId))
	{
		return EPDItemContainerResult::InvalidRequest;
	}
	FPDItemInstance Probe = Incoming;
	Probe.Quantity = FMath::Min(Incoming.Quantity, Definition->MaxStackSize);
	FString Error;
	if (!Catalog.ValidateInstance(Probe, Error))
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	if (!FitsWeight(Definition->Weight * Incoming.Quantity, Catalog))
	{
		return EPDItemContainerResult::OverWeight;
	}

	FPDItemContainer Plan = *this;
	TArray<FGuid> ChangedStacks;
	int32 Remaining = Incoming.Quantity;
	if (Definition->SupportsStacking())
	{
		for (FPDItemContainerEntry& Entry : Plan.Entries)
		{
			if (Remaining == 0)
			{
				break;
			}
			if (Entry.Item.ItemId != Incoming.ItemId || (MergeableStacks && !MergeableStacks->Contains(Entry.Item.InstanceId)))
			{
				continue;
			}
			const int32 Moved = FMath::Min(Definition->MaxStackSize - Entry.Item.Quantity, Remaining);
			if (Moved > 0)
			{
				Entry.Item.Quantity += Moved;
				ChangedStacks.AddUnique(Entry.Item.InstanceId);
				Remaining -= Moved;
			}
		}
	}

	bool bIncomingIdUsed = false;
	while (Remaining > 0)
	{
		const int32 SlotIndex = Plan.FindFirstEmptySlot();
		if (SlotIndex == INDEX_NONE)
		{
			return EPDItemContainerResult::NotEnoughSlots;
		}

		FPDItemInstance Placed = Incoming;
		Placed.Quantity = FMath::Min(Remaining, Definition->MaxStackSize);
		if (bIncomingIdUsed)
		{
			Placed.InstanceId = FGuid::NewGuid();
		}
		bIncomingIdUsed = true;
		Plan.AddEntrySorted(SlotIndex, Placed);
		ChangedStacks.AddUnique(Placed.InstanceId);
		Remaining -= Placed.Quantity;
	}

	*this = MoveTemp(Plan);
	if (OutChangedStacks) *OutChangedStacks = MoveTemp(ChangedStacks);
	return EPDItemContainerResult::Success;
}

void FPDItemContainer::CompactSlots()
{
	for (int32 Index = 0; Index < Entries.Num(); ++Index) Entries[Index].SlotIndex = Index;
}

EPDItemContainerResult FPDItemContainer::TryRemove(
	int32 SlotIndex,
	int32 Quantity,
	FPDItemInstance& OutRemoved)
{
	const int32 EntryIndex = FindEntryIndex(SlotIndex);
	if (EntryIndex == INDEX_NONE || Quantity < 1)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	FPDItemInstance& Item = Entries[EntryIndex].Item;
	if (Quantity > Item.Quantity)
	{
		return EPDItemContainerResult::NotEnoughQuantity;
	}

	if (Quantity == Item.Quantity)
	{
		OutRemoved = Item;
		Entries.RemoveAt(EntryIndex);
		return EPDItemContainerResult::Success;
	}

	OutRemoved = Item;
	OutRemoved.Quantity = Quantity;
	OutRemoved.InstanceId = FGuid::NewGuid();
	Item.Quantity -= Quantity;
	return EPDItemContainerResult::Success;
}

EPDItemContainerResult FPDItemContainer::TryMove(int32 FromSlot, int32 ToSlot)
{
	const int32 EntryIndex = FindEntryIndex(FromSlot);
	if (EntryIndex == INDEX_NONE || FromSlot == ToSlot ||
		!IsValidSlotIndex(ToSlot) || FindEntryIndex(ToSlot) != INDEX_NONE)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	const FPDItemInstance Item = Entries[EntryIndex].Item;
	Entries.RemoveAt(EntryIndex);
	AddEntrySorted(ToSlot, Item);
	return EPDItemContainerResult::Success;
}

EPDItemContainerResult FPDItemContainer::TrySwap(int32 SlotA, int32 SlotB)
{
	FPDItemContainerEntry* EntryA = FindEntry(SlotA);
	FPDItemContainerEntry* EntryB = FindEntry(SlotB);
	if (!EntryA || !EntryB || SlotA == SlotB)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	Swap(EntryA->Item, EntryB->Item);
	return EPDItemContainerResult::Success;
}

EPDItemContainerResult FPDItemContainer::TryMerge(
	int32 FromSlot,
	int32 ToSlot,
	const UPDItemCatalog& Catalog,
	int32& OutMovedQuantity)
{
	OutMovedQuantity = 0;
	FPDItemContainerEntry* From = FindEntry(FromSlot);
	FPDItemContainerEntry* To = FindEntry(ToSlot);
	if (!From || !To || FromSlot == ToSlot || From->Item.ItemId != To->Item.ItemId)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	const UPDItemDefinition* Definition = Catalog.FindDefinition(From->Item.ItemId);
	if (!Definition)
	{
		return EPDItemContainerResult::UnknownItem;
	}
	if (!Definition->SupportsStacking())
	{
		return EPDItemContainerResult::NotStackable;
	}

	const int32 Space = Definition->MaxStackSize - To->Item.Quantity;
	if (Space <= 0)
	{
		return EPDItemContainerResult::StackFull;
	}

	OutMovedQuantity = FMath::Min(From->Item.Quantity, Space);
	To->Item.Quantity += OutMovedQuantity;
	From->Item.Quantity -= OutMovedQuantity;
	if (From->Item.Quantity == 0)
	{
		Entries.RemoveAt(FindEntryIndex(FromSlot));
	}
	return EPDItemContainerResult::Success;
}

EPDItemContainerResult FPDItemContainer::TrySplit(
	int32 SlotIndex,
	int32 Quantity,
	const UPDItemCatalog& Catalog,
	int32& OutNewSlot)
{
	OutNewSlot = INDEX_NONE;
	const int32 EntryIndex = FindEntryIndex(SlotIndex);
	if (EntryIndex == INDEX_NONE)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	const UPDItemDefinition* Definition = Catalog.FindDefinition(Entries[EntryIndex].Item.ItemId);
	if (!Definition)
	{
		return EPDItemContainerResult::UnknownItem;
	}
	if (!Definition->SupportsStacking())
	{
		return EPDItemContainerResult::NotStackable;
	}
	if (Quantity < 1 || Quantity >= Entries[EntryIndex].Item.Quantity)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	const int32 NewSlot = FindFirstEmptySlot();
	if (NewSlot == INDEX_NONE)
	{
		return EPDItemContainerResult::NotEnoughSlots;
	}

	FPDItemInstance SplitItem = Entries[EntryIndex].Item;
	SplitItem.Quantity = Quantity;
	SplitItem.InstanceId = FGuid::NewGuid();
	Entries[EntryIndex].Item.Quantity -= Quantity;
	AddEntrySorted(NewSlot, SplitItem);
	OutNewSlot = NewSlot;
	return EPDItemContainerResult::Success;
}

EPDItemContainerResult FPDItemContainer::TryConsumeByItemId(FGameplayTag ItemId, int32 Quantity)
{
	if (!ItemId.IsValid() || Quantity < 1)
	{
		return EPDItemContainerResult::InvalidRequest;
	}
	if (CountByItemId(ItemId) < Quantity)
	{
		return EPDItemContainerResult::NotEnoughQuantity;
	}

	int32 Remaining = Quantity;
	for (int32 EntryIndex = 0; EntryIndex < Entries.Num() && Remaining > 0;)
	{
		FPDItemInstance& Item = Entries[EntryIndex].Item;
		if (Item.ItemId != ItemId)
		{
			++EntryIndex;
			continue;
		}

		const int32 Used = FMath::Min(Item.Quantity, Remaining);
		Item.Quantity -= Used;
		Remaining -= Used;
		if (Item.Quantity == 0)
		{
			Entries.RemoveAt(EntryIndex);
		}
		else
		{
			++EntryIndex;
		}
	}
	return EPDItemContainerResult::Success;
}

EPDItemContainerResult FPDItemContainer::TryTransferAll(
	FPDItemContainer& Source,
	int32 SourceSlot,
	FPDItemContainer& Destination,
	const UPDItemCatalog& Catalog)
{
	const int32 SourceEntryIndex = Source.FindEntryIndex(SourceSlot);
	if (&Source == &Destination || SourceEntryIndex == INDEX_NONE)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	FPDItemContainer DestinationPlan = Destination;
	const EPDItemContainerResult Result =
		DestinationPlan.TryAddAll(Source.Entries[SourceEntryIndex].Item, Catalog);
	if (Result != EPDItemContainerResult::Success)
	{
		return Result;
	}

	Source.Entries.RemoveAt(SourceEntryIndex);
	Destination = MoveTemp(DestinationPlan);
	return EPDItemContainerResult::Success;
}

EPDItemContainerResult FPDItemContainer::TryTransferToSlot(
	FPDItemContainer& Source,
	int32 SourceSlot,
	FPDItemContainer& Destination,
	int32 DestinationSlot,
	const UPDItemCatalog& Catalog)
{
	const int32 SourceEntryIndex = Source.FindEntryIndex(SourceSlot);
	if (&Source == &Destination || SourceEntryIndex == INDEX_NONE ||
		!Destination.IsValidSlotIndex(DestinationSlot) ||
		Destination.FindEntryIndex(DestinationSlot) != INDEX_NONE)
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	const FPDItemInstance Item = Source.Entries[SourceEntryIndex].Item;
	const UPDItemDefinition* Definition = Catalog.FindDefinition(Item.ItemId);
	if (!Definition)
	{
		return EPDItemContainerResult::UnknownItem;
	}
	if (Destination.FindByInstanceId(Item.InstanceId))
	{
		return EPDItemContainerResult::InvalidRequest;
	}
	if (!Destination.FitsWeight(Definition->Weight * Item.Quantity, Catalog))
	{
		return EPDItemContainerResult::OverWeight;
	}

	Source.Entries.RemoveAt(SourceEntryIndex);
	Destination.AddEntrySorted(DestinationSlot, Item);
	return EPDItemContainerResult::Success;
}

EPDItemContainerResult FPDItemContainer::TrySetLoadedAmmo(
	const FGuid& InstanceId,
	int32 LoadedAmmo,
	FGameplayTag LoadedAmmoItemId,
	const UPDItemCatalog& Catalog)
{
	int32 SlotIndex = INDEX_NONE;
	if (!FindByInstanceId(InstanceId, &SlotIndex))
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	FPDItemContainerEntry* Entry = FindEntry(SlotIndex);
	FPDItemInstance Updated = Entry->Item;
	Updated.LoadedAmmo = LoadedAmmo;
	Updated.LoadedAmmoItemId = LoadedAmmoItemId;
	FString Error;
	if (!Catalog.ValidateInstance(Updated, Error))
	{
		return EPDItemContainerResult::InvalidRequest;
	}

	Entry->Item = Updated;
	return EPDItemContainerResult::Success;
}

int32 FPDItemContainer::AddUpTo(FGameplayTag ItemId, int32 Quantity, const UPDItemCatalog& Catalog)
{
	const UPDItemDefinition* Definition = Catalog.FindDefinition(ItemId);
	if (!Definition || Quantity < 1)
	{
		return 0;
	}

	// 무게가 허락하는 개수다. 무게가 없거나 한도가 없으면 무게로는 막히지 않는다.
	auto CountAllowedByWeight = [this, Definition, &Catalog]()
	{
		if (HasUnlimitedWeight() || Definition->Weight <= 0.0f)
		{
			return MAX_int32;
		}
		const float Room = MaxWeight - GetTotalWeight(Catalog) + PDItemContainer::WeightTolerance;
		return Room > 0.0f ? FMath::FloorToInt32(Room / Definition->Weight) : 0;
	};

	int32 Remaining = Quantity;
	if (Definition->SupportsStacking())
	{
		for (FPDItemContainerEntry& Entry : Entries)
		{
			if (Remaining <= 0)
			{
				break;
			}
			if (Entry.Item.ItemId != ItemId)
			{
				continue;
			}

			const int32 Added = FMath::Min3(
				Definition->MaxStackSize - Entry.Item.Quantity,
				Remaining,
				CountAllowedByWeight());
			if (Added > 0)
			{
				Entry.Item.Quantity += Added;
				Remaining -= Added;
			}
		}
	}

	while (Remaining > 0)
	{
		const int32 EmptySlot = FindFirstEmptySlot();
		const int32 Added = FMath::Min3(Definition->MaxStackSize, Remaining, CountAllowedByWeight());
		if (EmptySlot == INDEX_NONE || Added <= 0)
		{
			break;
		}

		AddEntrySorted(EmptySlot, FPDItemInstance::MakeNew(ItemId, Added));
		Remaining -= Added;
	}
	return Quantity - Remaining;
}

bool FPDItemContainer::Validate(const UPDItemCatalog& Catalog, FString& OutError) const
{
	OutError.Reset();
	TSet<FGuid> SeenIds;
	int32 PreviousSlot = INDEX_NONE;
	for (const FPDItemContainerEntry& Entry : Entries)
	{
		if (!IsValidSlotIndex(Entry.SlotIndex))
		{
			OutError = FString::Printf(TEXT("슬롯 %d이 범위를 벗어났습니다."), Entry.SlotIndex);
			return false;
		}
		if (Entry.SlotIndex <= PreviousSlot)
		{
			OutError = FString::Printf(TEXT("슬롯 %d이 겹치거나 순서가 어긋났습니다."), Entry.SlotIndex);
			return false;
		}
		PreviousSlot = Entry.SlotIndex;

		bool bAlreadySeen = false;
		SeenIds.Add(Entry.Item.InstanceId, &bAlreadySeen);
		if (bAlreadySeen)
		{
			OutError = FString::Printf(
				TEXT("InstanceId %s가 두 번 나옵니다."),
				*Entry.Item.InstanceId.ToString());
			return false;
		}

		FString ItemError;
		if (!Catalog.ValidateInstance(Entry.Item, ItemError))
		{
			OutError = FString::Printf(TEXT("슬롯 %d: %s"), Entry.SlotIndex, *ItemError);
			return false;
		}
	}
	return true;
}

bool FPDItemContainer::TryRestore(
	const TArray<FPDItemContainerEntry>& InEntries,
	const UPDItemCatalog& Catalog,
	FString& OutError)
{
	FPDItemContainer Plan = *this;
	Plan.Entries = InEntries;
	Plan.Entries.StableSort(
		[](const FPDItemContainerEntry& Left, const FPDItemContainerEntry& Right)
		{
			return Left.SlotIndex < Right.SlotIndex;
		});
	if (!Plan.Validate(Catalog, OutError))
	{
		return false;
	}

	*this = MoveTemp(Plan);
	return true;
}

bool FPDItemContainer::IsValidSlotIndex(int32 SlotIndex) const
{
	return SlotIndex >= 0 && (HasUnlimitedSlots() || SlotIndex < SlotCapacity);
}

int32 FPDItemContainer::FindEntryIndex(int32 SlotIndex) const
{
	return Entries.IndexOfByPredicate(
		[SlotIndex](const FPDItemContainerEntry& Entry)
		{
			return Entry.SlotIndex == SlotIndex;
		});
}

FPDItemContainerEntry* FPDItemContainer::FindEntry(int32 SlotIndex)
{
	const int32 EntryIndex = FindEntryIndex(SlotIndex);
	return EntryIndex != INDEX_NONE ? &Entries[EntryIndex] : nullptr;
}

void FPDItemContainer::AddEntrySorted(int32 SlotIndex, const FPDItemInstance& Item)
{
	int32 InsertIndex = 0;
	while (InsertIndex < Entries.Num() && Entries[InsertIndex].SlotIndex < SlotIndex)
	{
		++InsertIndex;
	}

	FPDItemContainerEntry Entry;
	Entry.SlotIndex = SlotIndex;
	Entry.Item = Item;
	Entries.Insert(MoveTemp(Entry), InsertIndex);
}

bool FPDItemContainer::FitsWeight(float AddedWeight, const UPDItemCatalog& Catalog) const
{
	return HasUnlimitedWeight() ||
		GetTotalWeight(Catalog) + AddedWeight <= MaxWeight + PDItemContainer::WeightTolerance;
}
