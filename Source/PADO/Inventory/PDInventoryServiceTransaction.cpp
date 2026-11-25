#include "Inventory/Struct/PDInventoryServiceTransaction.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"

EPDItemContainerResult UPDInventoryComponent::ServerApplyServiceTransaction(
	const FPDInventoryServiceTransaction& Transaction, bool& bOutDeliveredToStash, TFunction<void()> BeforeNotify)
{
	bOutDeliveredToStash = false;
	if (!HasServerAuthority()) return EPDItemContainerResult::InvalidRequest;
	FPDInventoryReplicatedState Plan;
	const auto Result = PlanServiceTransaction(Transaction, Plan, bOutDeliveredToStash);
	if (Result == EPDItemContainerResult::Success) CommitState(MoveTemp(Plan), MoveTemp(BeforeNotify));
	return Result;
}

EPDItemContainerResult UPDInventoryComponent::PreviewServiceTransaction(
	const FPDInventoryServiceTransaction& Transaction, bool& bOutDeliveredToStash) const
{
	FPDInventoryReplicatedState Plan;
	return PlanServiceTransaction(Transaction, Plan, bOutDeliveredToStash);
}

EPDItemContainerResult UPDInventoryComponent::PlanServiceTransaction(
	const FPDInventoryServiceTransaction& Transaction, FPDInventoryReplicatedState& Plan, bool& bOutDeliveredToStash) const
{
	bOutDeliveredToStash = false;
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!Catalog || Transaction.ExpectedRevision != State.Revision || State.Revision == MAX_int32)
	{
		return EPDItemContainerResult::InvalidRequest;
	}
	Plan = State;
	TSet<int64> RemovedSlots;
	for (const FPDInventoryServiceRemoval& Removal : Transaction.Remove)
	{
		FPDItemContainer& Store = Removal.bStash ? Plan.Stash : Plan.Container;
		const int64 Key = static_cast<int64>(Removal.SlotIndex) * 2 + (Removal.bStash ? 1 : 0);
		const FPDItemInstance* Item = Store.FindBySlot(Removal.SlotIndex);
		if (Removal.SlotIndex < 0 || RemovedSlots.Contains(Key) || !Item || Item->InstanceId != Removal.InstanceId
			|| Item->ItemId != Removal.ItemId || Removal.Quantity <= 0 || Removal.Quantity > Item->Quantity)
		{
			return EPDItemContainerResult::InvalidRequest;
		}
		RemovedSlots.Add(Key);
		FPDItemInstance Removed;
		const EPDItemContainerResult Result = Store.TryRemove(Removal.SlotIndex, Removal.Quantity, Removed);
		if (Result != EPDItemContainerResult::Success) return Result;
	}
	for (const TPair<FGameplayTag, int32>& Material : Transaction.Consume)
	{
		if (!Material.Key.IsValid() || Material.Value <= 0) return EPDItemContainerResult::InvalidRequest;
		const int32 FromBag = FMath::Min(Plan.Container.CountByItemId(Material.Key), Material.Value);
		if (FromBag > 0 && Plan.Container.TryConsumeByItemId(Material.Key, FromBag) != EPDItemContainerResult::Success)
		{
			return EPDItemContainerResult::InvalidRequest;
		}
		const int32 FromStash = FMath::Min(Plan.Stash.CountByItemId(Material.Key), Material.Value - FromBag);
		if (FromStash > 0 && Plan.Stash.TryConsumeByItemId(Material.Key, FromStash) != EPDItemContainerResult::Success)
		{
			return EPDItemContainerResult::NotEnoughQuantity;
		}
		const int32 FromPocket = Material.Value - FromBag - FromStash;
		if (FromPocket > 0 && (!Transaction.bConsumeQuestSafePocket ||
			Plan.SafePocket.TryConsumeByItemId(Material.Key, FromPocket) != EPDItemContainerResult::Success))
			return EPDItemContainerResult::NotEnoughQuantity;
	}
	if (!Transaction.Grant.IsEmpty())
	{
		FPDItemContainer Bag = Plan.Container;
		bool bFitsBag = !Transaction.bGrantToStash;
		for (const FPDItemInstance& Item : Transaction.Grant)
		{
			FString Error;
			if (!Catalog->ValidateInstance(Item, Error)) return EPDItemContainerResult::InvalidRequest;
			if (bFitsBag && Bag.TryAddAll(Item, *Catalog) != EPDItemContainerResult::Success) bFitsBag = false;
		}
		if (bFitsBag)
		{
			Plan.Container = MoveTemp(Bag);
		}
		else
		{
			FPDItemContainer Stash = Plan.Stash;
			for (const FPDItemInstance& Item : Transaction.Grant)
			{
				const EPDItemContainerResult Result = Stash.TryAddAll(Item, *Catalog);
				if (Result != EPDItemContainerResult::Success) return Result;
			}
			Plan.Stash = MoveTemp(Stash);
			bOutDeliveredToStash = true;
		}
	}
	// Validate cross-store/equipment identities before assigning, without restoring or unequipping anything.
	TSet<FGuid> Ids;
	for (const FPDItemContainer* Store : {&Plan.Container, &Plan.Stash, &Plan.Equipment, &Plan.SafePocket})
	{
		for (const FPDItemContainerEntry& Entry : Store->GetEntries())
		{
			if (Ids.Contains(Entry.Item.InstanceId)) return EPDItemContainerResult::InvalidRequest;
			Ids.Add(Entry.Item.InstanceId);
		}
	}
	return EPDItemContainerResult::Success;
}
