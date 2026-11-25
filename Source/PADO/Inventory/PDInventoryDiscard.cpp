#include "PADO/Inventory/PDInventoryComponent.h"

#include "Core/Station/PDStationGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/PDItemExchangePolicy.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/PDWorldItemActor.h"

EPDItemContainerResult UPDInventoryComponent::PlanStationTrashItems(const TArray<FPDItemInstance>& Items,
	UPDLootContainerComponent*& OutTrash, FPDItemContainer& OutPlan, const int32 PreferredSlot) const
{
	OutTrash = nullptr;
	const auto* Station = GetWorld() ? GetWorld()->GetGameState<APDStationGameState>() : nullptr;
	if (Items.IsEmpty() || !Station) return EPDItemContainerResult::Success;
	OutTrash = Station->GetStationTrash();
	const auto* Catalog = OutTrash ? OutTrash->GetCatalog() : nullptr;
	if (!HasServerAuthority() || !Catalog || !PDItemExchangePolicy::CanExchangeItems(GetOwner()))
		return EPDItemContainerResult::InvalidRequest;
	OutPlan = OutTrash->GetContainer();
	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		EPDItemContainerResult Added;
		if (Index == 0 && PreferredSlot != INDEX_NONE && OutPlan.IsValidSlotIndex(PreferredSlot) && !OutPlan.FindBySlot(PreferredSlot))
		{
			// Direct dragging retains its chosen empty destination slot.
			FPDItemContainer Source(1, FPDItemContainer::UnlimitedWeight);
			Added = Source.TryAddAll(Items[Index], *Catalog);
			if (Added == EPDItemContainerResult::Success)
				Added = FPDItemContainer::TryTransferToSlot(Source, 0, OutPlan, PreferredSlot, *Catalog);
		}
		else Added = OutPlan.TryAddAll(Items[Index], *Catalog);
		if (Added != EPDItemContainerResult::Success) return Added;
	}
	return EPDItemContainerResult::Success;
}

FPDInventoryCommandResult UPDInventoryComponent::ExecuteStationDiscard(const FPDInventoryCommand& Command)
{
	FPDInventoryCommandResult Result;
	Result.Revision = State.Revision;
	const auto* Station = GetWorld() ? GetWorld()->GetGameState<APDStationGameState>() : nullptr;
	const auto* Hand = FindBodyHand();
	if (!HasServerAuthority() || !Station || !Hand || Hand->AreHandsBlocked() || !PDItemExchangePolicy::CanExchangeItems(GetOwner()))
	{
		Result.Status = EPDInventoryCommandStatus::NotAllowed;
		return Result;
	}
	const auto* Catalog = GetCatalog();
	if (!Catalog || !Station->GetStationTrash() || !Station->GetStationTrash()->GetCatalog())
	{
		Result.Status = EPDInventoryCommandStatus::NotReady;
		return Result;
	}
	const bool bEquipment = Command.Type == EPDInventoryCommandType::DropEquipment;
	const bool bStash = Command.Type == EPDInventoryCommandType::DropFromStash;
	const auto& SourceContainer = bEquipment ? State.Equipment : bStash ? State.Stash : State.Container;
	const auto* Source = SourceContainer.FindBySlot(Command.SourceSlot);
	if (!Source || Source->InstanceId != Command.ExpectedSourceId || Source->Quantity != Command.ExpectedSourceQuantity)
	{
		Result.Status = EPDInventoryCommandStatus::Stale;
		return Result;
	}
	if (bEquipment && State.SelectedEquipmentSlot == Command.SourceSlot)
	{
		const auto* Held = Hand->GetHeldItem();
		if (!Held || !Held->IsEquippedBy(this) || Held->GetItemInstance().InstanceId != Source->InstanceId)
		{
			Result.Status = EPDInventoryCommandStatus::DropFailed;
			return Result;
		}
	}

	FPDInventoryReplicatedState Plan = State;
	RecordHeldWeaponAmmo(Plan, *Catalog);
	FPDItemInstance Removed;
	auto& From = bEquipment ? Plan.Equipment : bStash ? Plan.Stash : Plan.Container;
	Result.ContainerResult = From.TryRemove(Command.SourceSlot, bEquipment ? Source->Quantity : Command.Quantity, Removed);
	TArray<FPDItemInstance> Discarded;
	if (Result.ContainerResult == EPDItemContainerResult::Success)
	{
		Discarded.Add(Removed);
		if (bEquipment)
		{
			if (Plan.SelectedEquipmentSlot == Command.SourceSlot) Plan.SelectedEquipmentSlot = INDEX_NONE;
			TakeStoredItems(Plan, Command.SourceSlot, Discarded);
			Result.ContainerResult = PlanEquipmentStorage(Plan, *Catalog, true, &Discarded);
		}
	}
	if (Result.ContainerResult != EPDItemContainerResult::Success)
	{
		Result.Status = EPDInventoryCommandStatus::Rejected;
		return Result;
	}

	UPDLootContainerComponent* Trash = nullptr;
	FPDItemContainer TrashPlan;
	Result.ContainerResult = PlanStationTrashItems(Discarded, Trash, TrashPlan, Command.TargetSlot);
	if (Result.ContainerResult != EPDItemContainerResult::Success)
	{
		Result.Status = Result.ContainerResult == EPDItemContainerResult::NotEnoughSlots
			? EPDInventoryCommandStatus::StationTrashFull : EPDInventoryCommandStatus::Rejected;
		return Result;
	}
	// No state, actor, equipment effect or notification is changed until the entire batch fits.
	if (bEquipment) InterruptEquipmentChange();
	CommitState(MoveTemp(Plan), [&] { Trash->ServerCommitContainer(MoveTemp(TrashPlan)); });
	if (auto* Viewer = Cast<APlayerState>(GetOwner()))
		for (const auto& Item : Discarded) Trash->ServerRevealItemKindFor(Viewer, Item.ItemId);
	if (bEquipment) SyncHandWithSelection();
	Result.Status = EPDInventoryCommandStatus::Applied;
	Result.Revision = State.Revision;
	return Result;
}
