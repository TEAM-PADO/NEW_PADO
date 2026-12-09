#include "PDAIEquipmentComponent.h"

#include "PDAIEquipmentPreset.h"
#include "PDAIAmmoSupplyPolicy.h"
#include "PADO/AI/PDAICharacterBase.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Inventory/Loot/PDCorpseLootComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDAIEquipment, Log, All);

UPDAIEquipmentComponent::UPDAIEquipmentComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool UPDAIEquipmentComponent::HasServerAuthority() const
{
	return GetOwner() && GetOwner()->HasAuthority() && GetNetMode() != NM_Client;
}

void UPDAIEquipmentComponent::SetEquipmentPreset(UPDAIEquipmentPreset* NewPreset)
{
	if (!HasServerAuthority()) return;
	const APDCharacterBase* Body = Cast<APDCharacterBase>(GetOwner());
	if (!Body || !Body->IsAlive()) return;
	UPDAIEquipmentPreset* Previous = EquipmentPreset;
	EquipmentPreset = NewPreset;
	if (RefreshEquipment() == EPDAIEquipmentApplyResult::Failed) EquipmentPreset = Previous;
}

EPDAIEquipmentApplyResult UPDAIEquipmentComponent::RefreshEquipment()
{
	if (bApplyingPreset) return EPDAIEquipmentApplyResult::NotReady;
	EPDAIEquipmentApplyResult Result;
	{
		TGuardValue<bool> Guard(bApplyingPreset, true);
		Result = ApplyEquipment();
	}
	if (Result == EPDAIEquipmentApplyResult::Applied)
	{
		UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Cast<APawn>(GetOwner()));
		if (BoundInventory.Get() != Inventory)
		{
			if (UPDInventoryComponent* Previous = BoundInventory.Get())
				Previous->OnInventoryChanged.RemoveDynamic(this, &ThisClass::HandleInventoryChanged);
			BoundInventory = Inventory;
			if (Inventory) Inventory->OnInventoryChanged.AddUniqueDynamic(this, &ThisClass::HandleInventoryChanged);
		}
		HandleInventoryChanged();
	}
	return Result;
}

void UPDAIEquipmentComponent::HandleInventoryChanged()
{
	const APDAICharacterBase* Body = Cast<APDAICharacterBase>(GetOwner());
	UPDInventoryComponent* Inventory = BoundInventory.Get();
	if (!HasServerAuthority() || bApplyingPreset || bSupplyingAmmo || !Body || !Body->IsAlive()
		|| Body->GetCorpseLootComponent()->IsCorpse() || !Inventory || !AppliedPreset || !AppliedPreset->AmmoSupplyPolicy) return;
	TGuardValue<bool> Guard(bSupplyingAmmo, true);
	AppliedPreset->AmmoSupplyPolicy->RefillAmmo(*Inventory, AppliedPreset->StartingItems);
}

void UPDAIEquipmentComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UPDInventoryComponent* Inventory = BoundInventory.Get())
		Inventory->OnInventoryChanged.RemoveDynamic(this, &ThisClass::HandleInventoryChanged);
	BoundInventory.Reset();
	Super::EndPlay(EndPlayReason);
}

EPDAIEquipmentApplyResult UPDAIEquipmentComponent::ApplyEquipment()
{
	APDCharacterBase* Body = Cast<APDCharacterBase>(GetOwner());
	UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Body);
	if (!HasServerAuthority() || !Body || !Body->IsAlive() || !Inventory || !Inventory->GetAbilitySystem())
		return EPDAIEquipmentApplyResult::NotReady;
	if (bPresetApplied && AppliedPreset == EquipmentPreset)
	{
		// 빙의·BeginPlay 재호출로 소비한 물품이나 이미 벗은 장비를 다시 만들지 않는다.
		Inventory->RefreshEquipmentEffects();
		Inventory->RefreshEquipmentVisuals();
		return EPDAIEquipmentApplyResult::Applied;
	}
	const UPDItemCatalog* Catalog = Inventory->GetCatalog();
	if (!Catalog) return EPDAIEquipmentApplyResult::NotReady;
	FPDPersonalItemSnapshot Plan = Inventory->MakeSnapshot();
	FPDItemContainer Storage;
	FString Error;
	if (!Storage.TryRestore(Plan.Inventory, *Catalog, Error)) return EPDAIEquipmentApplyResult::Failed;
	bool bChanged = false;
	for (const int32 Slot : UPDAIEquipmentPreset::GetSlots())
	{
		const UPDItemDefinition* Reference = EquipmentPreset ? EquipmentPreset->GetDefinitionForSlot(Slot) : nullptr;
		// 기존 착용 전용 프리셋은 BP가 별도로 지급한 무기에 관여하지 않는다.
		if (UPDInventoryComponent::IsWeaponSlot(Slot) && !Reference &&
			(!AppliedPreset || !AppliedPreset->GetDefinitionForSlot(Slot))) continue;
		const UPDItemDefinition* Definition = Reference ? Catalog->FindDefinition(Reference->ItemId) : nullptr;
		if (Reference && (!Definition || !UPDAIEquipmentPreset::CanUseInSlot(*Definition, Slot, Error)))
		{
			UE_LOG(LogPDAIEquipment, Error, TEXT("%s: 프리셋을 적용하지 않았습니다: %s %s"),
				*GetNameSafe(Body), *GetNameSafe(Reference), *Error);
			return EPDAIEquipmentApplyResult::Failed;
		}
		const int32 Index = Plan.Equipment.IndexOfByPredicate([Slot](const FPDItemContainerEntry& Entry) { return Entry.SlotIndex == Slot; });
		if (Index != INDEX_NONE && Definition && Plan.Equipment[Index].Item.ItemId == Definition->ItemId) continue;
		if (Index != INDEX_NONE)
		{
			// 교체한 장비도 소지품이다. 삭제하지 않고 수납하며, 최종 용량이 모자라면 전체 변경을 거절한다.
			if (Storage.TryAddAll(Plan.Equipment[Index].Item, *Catalog) != EPDItemContainerResult::Success)
				return EPDAIEquipmentApplyResult::Failed;
			Plan.Equipment.RemoveAt(Index);
			bChanged = true;
		}
		if (Definition)
		{
			FPDItemInstance Item;
			const FPDItemContainerEntry* Stored = Storage.GetEntries().FindByPredicate([Definition](const FPDItemContainerEntry& Candidate)
			{
				return Candidate.Item.ItemId == Definition->ItemId;
			});
			if (Stored)
			{
				const int32 StoredSlot = Stored->SlotIndex;
				if (Storage.TryRemove(StoredSlot, 1, Item) != EPDItemContainerResult::Success) return EPDAIEquipmentApplyResult::Failed;
			}
			else
			{
				Item = FPDItemInstance::MakeNew(Definition->ItemId, 1);
				// 새로 지급하는 무기만 장전한다. 보관 중이던 무기는 남은 탄수와 탄종을 유지한다.
				if (const UPDItemMagazineTrait* Magazine = Definition->FindTrait<UPDItemMagazineTrait>())
				{
					Item.LoadedAmmo = Magazine->Capacity;
					Item.LoadedAmmoItemId = EquipmentPreset->ResolveStartingLoadedAmmo(*Magazine, *Catalog);
				}
			}
			FPDItemContainerEntry& Entry = Plan.Equipment.AddDefaulted_GetRef();
			Entry.SlotIndex = Slot;
			Entry.Item = Item;
			bChanged = true;
		}
	}
	const bool bGrantStartingItems = EquipmentPreset && !bStartingItemsGranted;
	if (bGrantStartingItems)
	{
		Plan.Quickslots.SetNum(UPDInventoryComponent::QuickslotCount);
		for (const FPDAIStartingItem& Supply : EquipmentPreset->StartingItems)
		{
			const UPDItemDefinition* Definition = Supply.Definition ? Catalog->FindDefinition(Supply.Definition->ItemId) : nullptr;
			if (!Definition || Supply.Quantity <= 0 || Supply.Quickslot < INDEX_NONE || Supply.Quickslot >= UPDInventoryComponent::QuickslotCount)
				return EPDAIEquipmentApplyResult::Failed;
			if (Supply.Quickslot != INDEX_NONE)
			{
				if (!Definition->CanRegisterQuickslot()) return EPDAIEquipmentApplyResult::Failed;
				Plan.Quickslots[Supply.Quickslot] = Definition->ItemId;
			}
			if (Storage.TryAddAll(FPDItemInstance::MakeNew(Definition->ItemId, Supply.Quantity), *Catalog) != EPDItemContainerResult::Success)
				return EPDAIEquipmentApplyResult::Failed;
			bChanged = true;
		}
	}
	if (bChanged)
	{
		const int32 SelectedWeapon = Inventory->GetSelectedEquipmentSlot();
		const int32 SelectedQuickslot = Inventory->GetSelectedQuickslot();
		Plan.Inventory = Storage.GetEntries();
		if (!Inventory->ServerApplySnapshot(Plan, Error))
		{
			UE_LOG(LogPDAIEquipment, Error, TEXT("%s: 기존 소지품을 유지합니다: %s"), *GetNameSafe(Body), *Error);
			return EPDAIEquipmentApplyResult::Failed;
		}
		if (SelectedQuickslot != INDEX_NONE) Inventory->ServerSelectQuickslot(SelectedQuickslot);
		else if (!Inventory->ServerSelectEquipmentSlot(SelectedWeapon))
		{
			for (int32 Slot = 0; Slot < UPDInventoryComponent::WeaponSlotCount; ++Slot)
				if (Inventory->ServerSelectEquipmentSlot(Slot)) break;
		}
	}
	AppliedPreset = EquipmentPreset;
	bPresetApplied = true;
	bStartingItemsGranted |= bGrantStartingItems;
	return EPDAIEquipmentApplyResult::Applied;
}

int32 UPDAIEquipmentComponent::ApplyCorpseLoot(UPDLootContainerComponent& Corpse) const
{
	const UPDAIEquipmentPreset* Preset = AppliedPreset ? AppliedPreset.Get() : EquipmentPreset.Get();
	if (!HasServerAuthority() || !Preset) return 0;
	int32 Changed = 0;
	// 적 전용 무기는 플레이어 손 자세·조준 데이터가 없어 주워도 들 수 없다. 플레이어용으로 바꾸거나 시체에서 뺀다.
	for (const TPair<TObjectPtr<UPDItemDefinition>, TObjectPtr<UPDItemDefinition>>& Pair : Preset->CorpseWeaponReplacements)
	{
		if (!Pair.Key || !Pair.Key->ItemId.IsValid()) continue;
		const int32 Count = Corpse.GetContainer().CountByItemId(Pair.Key->ItemId);
		if (Count <= 0) continue;
		FPDItemContainer Plan = Corpse.GetContainer();
		if (Plan.TryConsumeByItemId(Pair.Key->ItemId, Count) != EPDItemContainerResult::Success) continue;
		Corpse.ServerCommitContainer(MoveTemp(Plan));
		Changed += Count;
		if (!Pair.Value || !Pair.Value->ItemId.IsValid()) continue;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Corpse.ServerCreateItem(Pair.Value->ItemId, 1) != EPDItemContainerResult::Success)
				UE_LOG(LogPDAIEquipment, Warning, TEXT("%s: corpse has no room for %s"), *GetNameSafe(GetOwner()), *Pair.Value->ItemId.ToString());
		}
	}
	for (const FPDAIStartingItem& Item : Preset->CorpseBonusItems)
	{
		if (Item.Definition && Item.Definition->ItemId.IsValid() &&
			Corpse.ServerCreateItem(Item.Definition->ItemId, Item.Quantity) == EPDItemContainerResult::Success)
		{
			++Changed;
		}
	}
	return Changed;
}
