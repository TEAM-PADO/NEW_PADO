#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/PDServiceCraftRules.h"
#include "NPC/Service/PDServicePurchaseRules.h"
#include "Character/PDPlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/Struct/PDInventoryServiceTransaction.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "NPC/PDServiceNPC.h"

bool UPDServiceComponent::IsServiceItemUnlocked(const FPDServiceItemData& Item) const
{
	if (!Item.RequiredActiveQuest.IsNone()) return IsQuestInProgress(Item.RequiredActiveQuest);
	const FGameplayTag UnlockId = Item.SharedUnlockItemId.IsValid() ? Item.SharedUnlockItemId : Item.ItemId;
	if (!Item.bInitiallyUnlocked && !RuntimeState.UnlockedItems.HasTagExact(UnlockId)) return false;
	return !Item.RequiredUnlockItemId.IsValid() || RuntimeState.UnlockedItems.HasTagExact(Item.RequiredUnlockItemId);
}

FPDServiceResult UPDServiceComponent::ExecuteEconomy(const FPDServiceRequest& Request, const APDServiceNPC& NPC)
{
	FPDServiceResult Result;
	Result.RequestId = Request.RequestId;
	Result.Service = Request.Service;
	Result.Code = EPDServiceResultCode::InvalidRequest;
	Result.NewRevision = RuntimeState.Revision;
	const auto Fail = [&Result](EPDServiceResultCode Code, const TCHAR* Error)
	{
		Result.Code = Code;
		Result.Error = Error;
		return Result;
	};
	const APDPlayerController* Controller = Cast<APDPlayerController>(GetOwner());
	UPDInventoryComponent* Inventory = Controller && Controller->PlayerState ? Controller->PlayerState->FindComponentByClass<UPDInventoryComponent>() : nullptr;
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	const UDataTable* Table = GetServiceItems();
	if (!Catalog || !Table || RuntimeState.Revision == MAX_int64)
	{
		return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Service definition or inventory unavailable"));
	}
	if (Request.ViewRevision != RuntimeState.Revision) return Fail(EPDServiceResultCode::StaleRevision, TEXT("Runtime progress changed"));
	TMap<FGameplayTag, const FPDServiceItemData*> Definitions;
	for (const FName Name : Table->GetRowNames())
	{
		const FPDServiceItemData* Row = Table->FindRow<FPDServiceItemData>(Name, TEXT("NPC economy"), false);
		if (!Row || !Row->ItemId.IsValid() || Definitions.Contains(Row->ItemId))
			return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Invalid or duplicate service definition"));
		Definitions.Add(Row->ItemId, Row);
	}
	FPDInventoryServiceTransaction Transaction;
	Transaction.ExpectedRevision = Inventory->GetRevision();
	int64 MoneyDelta = 0;
	if (Request.Service == EPDServiceType::Sell)
	{
		TSet<int64> Slots;
		for (const FPDServiceSlot& Slot : Request.SourceSlots)
		{
			const FPDItemInstance* Item = (Slot.bStash ? Inventory->GetStash() : Inventory->GetContainer()).FindBySlot(Slot.SlotIndex);
			const int64 Key = static_cast<int64>(Slot.SlotIndex) * 2 + (Slot.bStash ? 1 : 0);
			if (Slots.Contains(Key) || !Item || Item->InstanceId != Slot.InstanceId || Slot.Quantity <= 0 || Item->Quantity < Slot.Quantity
				|| (Request.bInventorySale && Item->ItemId != Request.TargetId))
				return Fail(EPDServiceResultCode::NotOwned, TEXT("Sale slot identity/quantity changed"));
			Slots.Add(Key);
			const FPDServiceItemData* Row = Definitions.FindRef(Item->ItemId);
			// Sale uses the item's SellPrice only (provenance dropped, data README 10-20).
			// Unknown/training items, zero-value items (#20) and loaded weapons fail closed.
			if (!Row || !Catalog->FindDefinition(Item->ItemId) || Row->SellPrice <= 0 || Item->LoadedAmmo > 0)
				return Fail(EPDServiceResultCode::NotSellable, TEXT("Sale definition, price or loaded-weapon policy unavailable"));
			const int64 Value = static_cast<int64>(Row->SellPrice) * Slot.Quantity;
			if (MoneyDelta > MAX_int64 - Value) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Price overflow"));
			MoneyDelta += Value;
			FPDInventoryServiceRemoval& Removal = Transaction.Remove.AddDefaulted_GetRef();
			Removal.bStash = Slot.bStash;
			Removal.SlotIndex = Slot.SlotIndex;
			Removal.InstanceId = Item->InstanceId;
			Removal.ItemId = Item->ItemId;
			Removal.Quantity = Slot.Quantity;
		}
		if (RuntimeState.Money > MAX_int64 - MoneyDelta) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Wallet overflow"));
	}
	else if (Request.Service == EPDServiceType::Buy || Request.Service == EPDServiceType::Craft || Request.Service == EPDServiceType::CoreCraft)
	{
		const FPDServiceItemData* Row = Definitions.FindRef(Request.TargetId);
		if (!Row || !Catalog->FindDefinition(Request.TargetId)) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Unknown service item"));
		if (Request.Service == EPDServiceType::Buy && !Row->bBuyable) return Fail(EPDServiceResultCode::NotForSale, TEXT("Item is not sold"));
		if (!IsServiceItemUnlocked(*Row)) return Fail(EPDServiceResultCode::Locked, TEXT("Item has not been unlocked"));
		int64 GrantCount = Request.Quantity;
		if (Request.Service == EPDServiceType::Buy)
		{
			const auto Unit = FPDServicePurchaseUnit::Resolve(*Catalog, *Row);
			if (!Unit.IsValid() || Request.Quantity < 1 || Request.Quantity > Unit.Maximum)
				return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Invalid purchase unit or quantity"));
			GrantCount = int64(Unit.Items) * Request.Quantity;
			const int64 Cost = int64(Unit.Price) * Request.Quantity;
			if (RuntimeState.Money < Cost) return Fail(EPDServiceResultCode::NotEnoughMoney, TEXT("Not enough money"));
			MoneyDelta = -Cost;
		}
		else
		{
			if (Row->CraftNPC != NPC.GetDataHandle().RowName)
				return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Recipe unavailable or wrong crafting NPC"));
			const FPDServiceCraftRecipe Recipe = FPDServiceCraftRecipe::Evaluate(*Row, *Catalog, *Inventory);
			if (!Recipe.IsValid()) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Invalid recipe or duplicate material definition"));
			if (Request.Quantity > Recipe.MaterialBatchLimit) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Material quantity overflow"));
			GrantCount = static_cast<int64>(Row->CraftYield) * Request.Quantity;
			// 의뢰 납품처럼 가방·창고 다음 안전주머니의 재료까지 쓴다.
			Transaction.bConsumeQuestSafePocket = true;
			for (const FPDServiceCraftRecipe::FMaterial& Material : Recipe.Materials)
			{
				if (const int64 Shortage = Material.Shortage(Request.Quantity); Shortage > 0)
					Result.Missing.Add({Material.ItemId, static_cast<int32>(Shortage)});
				Transaction.Consume.Add(Material.ItemId, static_cast<int32>(Material.Required(Request.Quantity)));
			}
			if (!Result.Missing.IsEmpty()) return Fail(EPDServiceResultCode::NotEnoughItems, TEXT("Materials missing"));
		}
		if (GrantCount <= 0 || GrantCount > MAX_int32) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Grant overflow"));
		const int32 StackSize = Catalog->FindDefinition(Row->ItemId)->MaxStackSize;
		if (StackSize <= 0 || GrantCount > int64(StackSize) * FPDInventoryServiceTransaction::MaxGrantStacks)
			return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Grant batch exceeds stack limit"));
		while (GrantCount > 0)
		{
			const int32 Count = static_cast<int32>(FMath::Min<int64>(GrantCount, StackSize));
			Transaction.Grant.Add(FPDItemInstance::MakeNew(Row->ItemId, Count));
			GrantCount -= Count;
		}
	}
	else return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Service planner is not implemented for this service"));
	bool bStash = false;
	const EPDItemContainerResult Applied = Inventory->ServerApplyServiceTransaction(Transaction, bStash, [this, MoneyDelta, &Request, Inventory]
	{
		// Inventory state is already assigned, but no callbacks have run. Observers see the complete transaction.
		RuntimeState.Money += MoneyDelta;
		++RuntimeState.Revision;
		CaptureCommit(Request, Inventory);
	});
	if (Applied != EPDItemContainerResult::Success)
	{
		const bool bNoSpace = Applied == EPDItemContainerResult::OverWeight || Applied == EPDItemContainerResult::NotEnoughSlots;
		return Fail(bNoSpace ? EPDServiceResultCode::NoSpace : EPDServiceResultCode::InvalidRequest, TEXT("Inventory transaction rejected without changes"));
	}
	Result.Code = EPDServiceResultCode::Success;
	Result.DeliveredTo = Transaction.Grant.IsEmpty() ? EPDServiceDelivery::None : bStash ? EPDServiceDelivery::Stash : EPDServiceDelivery::Inventory;
	Result.NewRevision = RuntimeState.Revision;
	Result.InventoryRevision = Inventory->GetRevision();
	// SaveState=None: this is session-only, no save operation has been requested or acknowledged.
	OnRuntimeChanged.Broadcast();
	return Result;
}
