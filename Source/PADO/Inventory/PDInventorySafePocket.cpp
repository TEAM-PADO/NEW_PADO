#include "Inventory/PDInventoryComponent.h"

#include "GameFramework/PlayerState.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"

namespace PDSafePocket
{
	/** 지정한 빈 칸에 넣으며 기존 컨테이너의 칸·무게·스택 검사를 그대로 쓴다. */
	EPDItemContainerResult Insert(FPDItemContainer& To, int32 Slot, const FPDItemInstance& Item, const UPDItemCatalog& Catalog)
	{
		if (Slot == INDEX_NONE) return To.TryAddAll(Item, Catalog);
		FPDItemContainer Temporary(1, FPDItemContainer::UnlimitedWeight);
		const EPDItemContainerResult Result = Temporary.TryAddAll(Item, Catalog);
		return Result == EPDItemContainerResult::Success
			? FPDItemContainer::TryTransferToSlot(Temporary, 0, To, Slot, Catalog) : Result;
	}
}

FPDInventoryCommandResult UPDInventoryComponent::ServerExecuteSafePocketCommand(
	const FPDInventoryCommand& Command, UPDLootContainerComponent* LootContainer)
{
	using Location = EPDInventoryLocation;
	FPDInventoryCommandResult Result;
	Result.Revision = State.Revision;
	if (!HasServerAuthority() || Command.Type != EPDInventoryCommandType::TransferSafePocket ||
		(Command.SourceLocation != Location::SafePocket && Command.TargetLocation != Location::SafePocket) ||
		Command.SourceLocation == Command.TargetLocation)
	{
		Result.Status = EPDInventoryCommandStatus::NotAllowed;
		return Result;
	}
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!Catalog) return Result;
	FPDInventoryReplicatedState Plan = State;
	RecordHeldWeaponAmmo(Plan, *Catalog);
	FPDItemContainer LootPlan = LootContainer ? LootContainer->GetContainer() : FPDItemContainer();
	const auto Resolve = [&](Location Where) -> FPDItemContainer*
	{
		switch (Where)
		{
		case Location::Inventory: return &Plan.Container;
		case Location::Equipment: return &Plan.Equipment;
		case Location::SafePocket: return &Plan.SafePocket;
		case Location::Stash: return &Plan.Stash;
		case Location::LootContainer: return LootContainer ? &LootPlan : nullptr;
		default: return nullptr;
		}
	};
	FPDItemContainer* From = Resolve(Command.SourceLocation);
	FPDItemContainer* To = Resolve(Command.TargetLocation);
	if (!From || !To)
	{
		Result.Status = EPDInventoryCommandStatus::NotAllowed;
		return Result;
	}
	const FPDItemInstance* Source = From->FindBySlot(Command.SourceSlot);
	const FPDItemInstance* Target = To->FindBySlot(Command.TargetSlot);
	if (!Source || Source->InstanceId != Command.ExpectedSourceId || Source->Quantity != Command.ExpectedSourceQuantity ||
		(Command.ExpectedTargetId.IsValid() ? !Target || Target->InstanceId != Command.ExpectedTargetId : Target != nullptr))
	{
		Result.Status = EPDInventoryCommandStatus::Stale;
		return Result;
	}
	const bool bLoot = Command.SourceLocation == Location::LootContainer || Command.TargetLocation == Location::LootContainer;
	APlayerState* Viewer = Cast<APlayerState>(GetOwner());
	if (bLoot && (!Viewer || !LootContainer ||
		(Command.SourceLocation == Location::LootContainer && !LootContainer->IsRevealedFor(Viewer, Source->InstanceId)) ||
		(Command.TargetLocation == Location::LootContainer && Target && !LootContainer->IsRevealedFor(Viewer, Target->InstanceId))))
	{
		Result.Status = EPDInventoryCommandStatus::NotAllowed;
		return Result;
	}
	Result.Status = EPDInventoryCommandStatus::Rejected;
	Result.ContainerResult = EPDItemContainerResult::InvalidRequest;
	const FPDItemInstance Original = *Source;
	const UPDItemDefinition* Definition = Catalog->FindDefinition(Original.ItemId);
	int32 Quantity = Command.Quantity == 0 ? Original.Quantity : Command.Quantity;
	if (!Definition || Quantity <= 0 || Quantity > Original.Quantity ||
		(Command.TargetLocation == Location::Equipment && !CanEquipToSlot(Original, Command.TargetSlot))) return Result;

	const bool bMerge = Target && !Command.bForceSwap && Target->ItemId == Original.ItemId && Definition->SupportsStacking();
	const bool bSwap = Target && !bMerge;
	if (bSwap && (Quantity != Original.Quantity ||
		(Command.SourceLocation == Location::Equipment && !CanEquipToSlot(*Target, Command.SourceSlot)))) return Result;
	if (bMerge)
	{
		Quantity = FMath::Min(Quantity, Definition->MaxStackSize - Target->Quantity);
		if (Quantity <= 0)
		{
			Result.ContainerResult = EPDItemContainerResult::StackFull;
			return Result;
		}
	}
	FPDItemInstance Other;
	if (Target) To->TryRemove(Command.TargetSlot, Target->Quantity, Other);
	FPDItemInstance Removed;
	Result.ContainerResult = From->TryRemove(Command.SourceSlot, Quantity, Removed);
	if (Result.ContainerResult != EPDItemContainerResult::Success) return Result;
	if (bMerge)
	{
		Other.Quantity += Removed.Quantity;
		Removed = Other;
	}
	TArray<FGuid> KnownLootIds;
	Result.ContainerResult = Command.TargetLocation == Location::LootContainer
		? LootContainer->PlanKnownInsertion(*To, Removed, Command.TargetSlot, *Catalog, Viewer, KnownLootIds)
		: PDSafePocket::Insert(*To, Command.TargetSlot, Removed, *Catalog);
	if (Result.ContainerResult != EPDItemContainerResult::Success) return Result;
	if (bSwap)
	{
		Result.ContainerResult = PDSafePocket::Insert(*From, Command.SourceSlot, Other, *Catalog);
		if (Result.ContainerResult != EPDItemContainerResult::Success) return Result;
	}
	const bool bEquipment = Command.SourceLocation == Location::Equipment || Command.TargetLocation == Location::Equipment;
	if (bEquipment)
	{
		Result.ContainerResult = PlanEquipmentStorage(Plan, *Catalog, true);
		if (Result.ContainerResult != EPDItemContainerResult::Success) return Result;
		if (Command.SourceLocation == Location::Equipment && !From->FindBySlot(Command.SourceSlot) && Plan.SelectedEquipmentSlot == Command.SourceSlot)
		{
			Plan.SelectedEquipmentSlot = INDEX_NONE;
		}
		InterruptEquipmentChange();
	}
	CommitState(MoveTemp(Plan));
	if (bLoot)
	{
		LootContainer->ServerCommitContainer(MoveTemp(LootPlan));
		LootContainer->ServerRevealItemsFor(Viewer, KnownLootIds);
	}
	if (bEquipment) SyncHandWithSelection();
	Result.Status = EPDInventoryCommandStatus::Applied;
	Result.Revision = State.Revision;
	return Result;
}
