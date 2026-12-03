#include "PADO/Inventory/PDInventoryComponent.h"

#include "Abilities/GameplayAbility.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_EquipmentStats.h"
#include "PADO/AbilitySystem/Effect/PDGE_MoveSpeedMultiplier.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Component/PDEquipmentVisualComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemContainerTrait.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Inventory/PDItemExchangePolicy.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDEquipment, Log, All);

void UPDInventoryComponent::InterruptEquipmentChange()
{
	if (APDCharacterBase* Body = GetCharacter()) Body->CancelTimedActions();
}

EPDEquipmentType UPDInventoryComponent::GetEquipmentSlotType(int32 Slot)
{
	static constexpr EPDEquipmentType Layout[] = {
		EPDEquipmentType::Weapon, EPDEquipmentType::Weapon, EPDEquipmentType::Headwear,
		EPDEquipmentType::BodyArmor, EPDEquipmentType::Backpack
	};
	return Slot >= 0 && Slot < UE_ARRAY_COUNT(Layout) ? Layout[Slot] : EPDEquipmentType::None;
}

bool UPDInventoryComponent::CanEquipToSlot(const FPDItemInstance& Item, int32 Slot) const
{
	const UPDItemCatalog* Catalog = GetCatalog();
	const UPDItemDefinition* Definition = Catalog ? Catalog->FindDefinition(Item.ItemId) : nullptr;
	return Definition && Item.Quantity == 1 && Definition->IsEquippable() &&
		Definition->GetEquipmentType() == GetEquipmentSlotType(Slot);
}

int32 UPDInventoryComponent::FindEquipmentSlotFor(const FPDItemInstance& Item, bool bRequireEmpty) const
{
	for (int32 Slot = 0; Slot < EquipmentSlotCount; ++Slot)
	{
		if (CanEquipToSlot(Item, Slot) && (!bRequireEmpty || !State.Equipment.FindBySlot(Slot))) return Slot;
	}
	return INDEX_NONE;
}

namespace PDInventoryStorage
{
	/** One section of the carried container. Base storage has no equipment slot. */
	struct FSection
	{
		int32 EquipmentSlot = INDEX_NONE;
		int32 FirstSlot = 0;
		int32 SlotCount = 0;

		bool Contains(int32 SlotIndex) const { return SlotIndex >= FirstSlot && SlotIndex < FirstSlot + SlotCount; }
	};

	/** Base storage first, then each worn container in StorageEquipmentSlots order. Empty when storage is unlimited. */
	TArray<FSection> MakeSections(int32 BaseSlots, const TArray<int32>& WornSlots)
	{
		TArray<FSection> Sections;
		if (BaseSlots <= 0) return Sections;
		Sections.Add({INDEX_NONE, 0, BaseSlots});
		int32 NextSlot = BaseSlots;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(UPDInventoryComponent::StorageEquipmentSlots); ++Index)
		{
			const int32 Count = WornSlots.IsValidIndex(Index) ? WornSlots[Index] : 0;
			Sections.Add({UPDInventoryComponent::StorageEquipmentSlots[Index], NextSlot, Count});
			NextSlot += Count;
		}
		return Sections;
	}

	int32 FindSection(const TArray<FSection>& Sections, int32 SlotIndex)
	{
		return Sections.IndexOfByPredicate([SlotIndex](const FSection& Section) { return Section.Contains(SlotIndex); });
	}
}

int32 UPDInventoryComponent::GetStorageSlotCapacity(int32 EquipmentSlot) const
{
	for (const PDInventoryStorage::FSection& Section : PDInventoryStorage::MakeSections(State.BaseSlotCapacity, State.WornStorageSlots))
	{
		if (Section.EquipmentSlot != INDEX_NONE && Section.EquipmentSlot == EquipmentSlot) return Section.SlotCount;
	}
	return 0;
}

int32 UPDInventoryComponent::GetStorageFirstSlot(int32 EquipmentSlot) const
{
	for (const PDInventoryStorage::FSection& Section : PDInventoryStorage::MakeSections(State.BaseSlotCapacity, State.WornStorageSlots))
	{
		if (Section.EquipmentSlot != INDEX_NONE && Section.EquipmentSlot == EquipmentSlot && Section.SlotCount > 0) return Section.FirstSlot;
	}
	return INDEX_NONE;
}

int32 UPDInventoryComponent::FindStorageEquipmentSlot(int32 InventorySlot) const
{
	const TArray<PDInventoryStorage::FSection> Sections = PDInventoryStorage::MakeSections(State.BaseSlotCapacity, State.WornStorageSlots);
	const int32 Index = PDInventoryStorage::FindSection(Sections, InventorySlot);
	return Index != INDEX_NONE ? Sections[Index].EquipmentSlot : INDEX_NONE;
}

bool UPDInventoryComponent::IsBackpackEmpty() const
{
	return !State.Container.GetEntries().ContainsByPredicate([this](const FPDItemContainerEntry& Entry)
	{
		return FindStorageEquipmentSlot(Entry.SlotIndex) == BackpackSlot;
	});
}

void UPDInventoryComponent::TakeStoredItems(FPDInventoryReplicatedState& Plan, int32 EquipmentSlot, TArray<FPDItemInstance>& OutItems) const
{
	for (const PDInventoryStorage::FSection& Section : PDInventoryStorage::MakeSections(Plan.BaseSlotCapacity, Plan.WornStorageSlots))
	{
		if (Section.EquipmentSlot == INDEX_NONE || Section.EquipmentSlot != EquipmentSlot) continue;
		for (int32 SlotIndex = Section.FirstSlot + Section.SlotCount - 1; SlotIndex >= Section.FirstSlot; --SlotIndex)
		{
			const FPDItemInstance* Stored = Plan.Container.FindBySlot(SlotIndex);
			FPDItemInstance Removed;
			if (Stored && Plan.Container.TryRemove(SlotIndex, Stored->Quantity, Removed) == EPDItemContainerResult::Success)
			{
				OutItems.Add(MoveTemp(Removed));
			}
		}
	}
}

bool UPDInventoryComponent::ServerSetBaseCapacityBonus(FName Source, int32 BonusSlots, float BonusWeight)
{
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Catalog || Source.IsNone() || BonusSlots < 0 || !FMath::IsFinite(BonusWeight) || BonusWeight < 0.0f)
	{
		return false;
	}

	TMap<FName, FBaseCapacityBonus> Bonuses = BaseCapacityBonuses;
	if (BonusSlots == 0 && BonusWeight == 0.0f)
	{
		Bonuses.Remove(Source);
	}
	else
	{
		Bonuses.Add(Source, { BonusSlots, BonusWeight });
	}
	int32 TotalSlots = 0;
	float TotalWeight = 0.0f;
	for (const TPair<FName, FBaseCapacityBonus>& Bonus : Bonuses)
	{
		TotalSlots += Bonus.Value.Slots;
		TotalWeight += Bonus.Value.Weight;
	}

	// 칸·무게 제한이 없는 인벤토리(0)는 그대로 둔다.
	FPDInventoryReplicatedState Plan = State;
	const int32 PreviousBaseSlots = Plan.BaseSlotCapacity;
	Plan.BaseSlotCapacity = SlotCapacity > 0 ? SlotCapacity + TotalSlots : 0;
	Plan.BaseMaxWeight = MaxWeight > 0.0f ? MaxWeight + TotalWeight : 0.0f;
	if (Plan.BaseSlotCapacity != PreviousBaseSlots || Plan.BaseMaxWeight != State.BaseMaxWeight)
	{
		if (PlanEquipmentStorage(Plan, *Catalog, false, nullptr, PreviousBaseSlots) != EPDItemContainerResult::Success)
		{
			UE_LOG(LogPDEquipment, Warning, TEXT("기본 칸 보너스(%s) 변경으로 칸 밖에 놓이는 물품이 있어 바꾸지 않았습니다: %d → %d칸."),
				*Source.ToString(), PreviousBaseSlots, Plan.BaseSlotCapacity);
			return false;
		}
		CommitState(MoveTemp(Plan));
	}
	BaseCapacityBonuses = MoveTemp(Bonuses);
	return true;
}

EPDItemContainerResult UPDInventoryComponent::PlanEquipmentStorage(
	FPDInventoryReplicatedState& Plan, const UPDItemCatalog& Catalog, bool bCheckRemoval, TArray<FPDItemInstance>* OutOverflow,
	int32 PreviousBaseSlotCapacity) const
{
	using namespace PDInventoryStorage;
	for (const FPDItemContainerEntry& Entry : Plan.Equipment.GetEntries())
	{
		if (!CanEquipToSlot(Entry.Item, Entry.SlotIndex)) return EPDItemContainerResult::InvalidRequest;
	}
	// Each worn container adds its own section and weight bonus, all the same way.
	TArray<int32> WornSlots;
	float AddedWeight = 0.0f;
	for (const int32 EquipmentSlot : StorageEquipmentSlots)
	{
		const FPDItemInstance* Old = State.Equipment.FindBySlot(EquipmentSlot);
		const FPDItemInstance* Worn = Plan.Equipment.FindBySlot(EquipmentSlot);
		const bool bChanged = (Old ? Old->InstanceId : FGuid()) != (Worn ? Worn->InstanceId : FGuid());
		const bool bHoldsItems = State.Container.GetEntries().ContainsByPredicate([this, EquipmentSlot](const FPDItemContainerEntry& Entry)
		{
			return FindStorageEquipmentSlot(Entry.SlotIndex) == EquipmentSlot;
		});
		if (bCheckRemoval && !OutOverflow && bChanged && Old && bHoldsItems) return EPDItemContainerResult::ContainerNotEmpty;
		const UPDItemDefinition* Definition = Worn ? Catalog.FindDefinition(Worn->ItemId) : nullptr;
		const UPDItemContainerTrait* Container = Definition ? Definition->FindTrait<UPDItemContainerTrait>() : nullptr;
		WornSlots.Add(Container ? Container->SlotCapacity : 0);
		AddedWeight += Container ? Container->AdditionalMaxWeight : 0.0f;
	}
	int64 Slots = 0;
	if (Plan.BaseSlotCapacity > 0)
	{
		Slots = Plan.BaseSlotCapacity;
		for (const int32 Count : WornSlots) Slots += Count;
	}
	const float Weight = Plan.BaseMaxWeight > 0.0f ? Plan.BaseMaxWeight + AddedWeight : 0.0f;
	if (Slots > MAX_int32 || !FMath::IsFinite(Weight)) return EPDItemContainerResult::InvalidRequest;

	// An item keeps its place within its section; sections after a resized one move with it.
	// Plan.WornStorageSlots (and the previous base when it changes) still describe Plan.Container here.
	const TArray<FSection> OldSections = MakeSections(
		PreviousBaseSlotCapacity != INDEX_NONE ? PreviousBaseSlotCapacity : Plan.BaseSlotCapacity, Plan.WornStorageSlots);
	const TArray<FSection> NewSections = MakeSections(Plan.BaseSlotCapacity, WornSlots);
	struct FDisplaced
	{
		FPDItemContainerEntry Entry;
		bool bTakenOff = false;
		bool bOutsideStorage = false;
	};
	TArray<FPDItemContainerEntry> Kept;
	TArray<FDisplaced> Displaced;
	for (FPDItemContainerEntry Entry : Plan.Container.GetEntries())
	{
		if (NewSections.IsEmpty())
		{
			Kept.Add(MoveTemp(Entry));
			continue;
		}
		const int32 Section = FindSection(OldSections, Entry.SlotIndex);
		const int32 Local = Section != INDEX_NONE ? Entry.SlotIndex - OldSections[Section].FirstSlot : INDEX_NONE;
		if (Section != INDEX_NONE && Local < NewSections[Section].SlotCount)
		{
			Entry.SlotIndex = NewSections[Section].FirstSlot + Local;
			Kept.Add(MoveTemp(Entry));
			continue;
		}
		bool bTakenOff = false;
		for (const int32 EquipmentSlot : StorageEquipmentSlots)
		{
			const FPDItemInstance* Old = State.Equipment.FindBySlot(EquipmentSlot);
			bTakenOff |= Old && Old->InstanceId == Entry.Item.InstanceId;
		}
		Displaced.Add({MoveTemp(Entry), bTakenOff, Section == INDEX_NONE});
	}

	// Overflow rule for live changes: a taken-off bag or vest keeps a slot in the inventory, the items of a
	// shrunk or removed section fill empty slots in their original order, and what still does not fit spills.
	// Restores and corpse transfers never move items; they fail instead. Spills go out highest original slot first.
	TArray<TPair<int32, FPDItemInstance>> Overflow;
	if (!Displaced.IsEmpty())
	{
		if (!OutOverflow) return EPDItemContainerResult::NotEnoughSlots;
		Displaced.StableSort([](const FDisplaced& A, const FDisplaced& B)
		{
			return A.bTakenOff != B.bTakenOff ? A.bTakenOff : A.Entry.SlotIndex < B.Entry.SlotIndex;
		});
		TSet<int32> UsedSlots;
		for (const FPDItemContainerEntry& Entry : Kept) UsedSlots.Add(Entry.SlotIndex);
		int32 NextFree = 0;
		for (FDisplaced& Item : Displaced)
		{
			while (NextFree < Slots && UsedSlots.Contains(NextFree)) ++NextFree;
			if (NextFree < Slots)
			{
				Item.Entry.SlotIndex = NextFree;
				UsedSlots.Add(NextFree);
				Kept.Add(MoveTemp(Item.Entry));
			}
			else if (Item.bTakenOff)
			{
				// No empty slot: the taken-off container replaces the item in the last base slot, which spills.
				const int32 LastBaseSlot = Plan.BaseSlotCapacity - 1;
				const int32 Evicted = Kept.IndexOfByPredicate([LastBaseSlot](const FPDItemContainerEntry& Entry) { return Entry.SlotIndex == LastBaseSlot; });
				if (Evicted == INDEX_NONE) return EPDItemContainerResult::NotEnoughSlots;
				Overflow.Emplace(LastBaseSlot, Kept[Evicted].Item);
				Item.Entry.SlotIndex = LastBaseSlot;
				Kept[Evicted] = MoveTemp(Item.Entry);
			}
			else if (!Item.bOutsideStorage)
			{
				Overflow.Emplace(Item.Entry.SlotIndex, Item.Entry.Item);
			}
			else
			{
				// Anything else placed beyond storage (an unequipped helmet into a full inventory) is rejected as before.
				return EPDItemContainerResult::NotEnoughSlots;
			}
		}
	}

	FPDItemContainer Resized(int32(Slots), Weight);
	FString Error;
	if (!Resized.TryRestore(Kept, Catalog, Error)) return EPDItemContainerResult::NotEnoughSlots;
	if (OutOverflow)
	{
		Overflow.StableSort([](const TPair<int32, FPDItemInstance>& A, const TPair<int32, FPDItemInstance>& B) { return A.Key > B.Key; });
		for (TPair<int32, FPDItemInstance>& Spilled : Overflow) OutOverflow->Add(MoveTemp(Spilled.Value));
	}
	Plan.Container = MoveTemp(Resized);
	Plan.WornStorageSlots = MoveTemp(WornSlots);
	return EPDItemContainerResult::Success;
}

bool UPDInventoryComponent::SpawnStorageOverflow(const TArray<FPDItemInstance>& Items, TArray<APDWorldItemActor*>& OutSpawned) const
{
	OutSpawned.Reset();
	if (Items.IsEmpty()) return true;
	const UPDHeldItemComponent* Hand = FindBodyHand();
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!HasServerAuthority() || !Hand || Hand->AreHandsBlocked() || !Catalog || !GetWorldItemClass()
		|| !PDItemExchangePolicy::CanExchangeItems(GetOwner())) return false;
	const FTransform DropTransform = Hand->MakeDropTransform();
	for (const FPDItemInstance& Item : Items)
	{
		APDWorldItemActor* Spawned = APDWorldItemActor::SpawnFromInstance(GetWorld(), GetWorldItemClass(),
			Catalog->FindDefinition(Item.ItemId), Item, DropTransform);
		if (!IsValid(Spawned))
		{
			for (APDWorldItemActor* Previous : OutSpawned) if (IsValid(Previous)) Previous->Destroy();
			OutSpawned.Reset();
			return false;
		}
		OutSpawned.Add(Spawned);
	}
	return true;
}

bool UPDInventoryComponent::RestoreSnapshotPlan(
	const FPDPersonalItemSnapshot& Snapshot, FPDInventoryReplicatedState& Plan, FString& OutError) const
{
	OutError.Reset();
	if (!FPDPersonalItemSnapshot::IsSupportedVersion(Snapshot.Version))
	{
		OutError = TEXT("Unsupported personal item snapshot version.");
		return false;
	}
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!Catalog)
	{
		OutError = TEXT("Item catalog is not ready.");
		return false;
	}
	Plan.Equipment = FPDItemContainer(EquipmentSlotCount, 0.0f);
	if (!Plan.Equipment.TryRestore(Snapshot.Equipment, *Catalog, OutError)) return false;
	for (const FPDItemContainerEntry& Entry : Plan.Equipment.GetEntries())
	{
		if (!CanEquipToSlot(Entry.Item, Entry.SlotIndex) || (Snapshot.Version == 1 && !IsWeaponSlot(Entry.SlotIndex)))
		{
			OutError = TEXT("Snapshot equipment does not match its slot category or version.");
			return false;
		}
	}
	Plan.Container = FPDItemContainer();
	if (PlanEquipmentStorage(Plan, *Catalog, false) != EPDItemContainerResult::Success)
	{
		OutError = TEXT("Invalid equipped container configuration.");
		return false;
	}
	if (!Plan.Container.TryRestore(Snapshot.Inventory, *Catalog, OutError)) return false;
	Plan.SafePocket = FPDItemContainer(1, FPDItemContainer::UnlimitedWeight);
	if (Snapshot.Version < 3 && !Snapshot.SafePocket.IsEmpty())
	{
		OutError = TEXT("Legacy snapshot cannot contain safe pocket items.");
		return false;
	}
	if (!Plan.SafePocket.TryRestore(Snapshot.SafePocket, *Catalog, OutError)) return false;
	return Plan.Stash.TryRestore(Snapshot.Stash, *Catalog, OutError);
}

void UPDInventoryComponent::RevokeEquipmentGrant(FPDEquipmentGrant& Grant)
{
	if (UPDAbilitySystemComponent* ASC = EquipmentAbilitySystem.Get())
	{
		for (FGameplayAbilitySpecHandle Handle : Grant.Abilities)
		{
			ASC->CancelAbilityHandle(Handle);
			ASC->ClearAbility(Handle);
		}
		for (FActiveGameplayEffectHandle Handle : Grant.Effects) ASC->RemoveActiveGameplayEffect(Handle);
	}
}

void UPDInventoryComponent::ClearEquipmentEffects()
{
	for (FPDEquipmentGrant& Grant : EquipmentGrants) RevokeEquipmentGrant(Grant);
	EquipmentGrants.Reset();
	if (UPDAbilitySystemComponent* ASC = EquipmentAbilitySystem.Get())
	{
		ASC->RemoveActiveGameplayEffect(EquipmentStatHandle);
		ASC->RemoveActiveGameplayEffect(OverweightHandle);
	}
	EquipmentStatHandle.Invalidate();
	OverweightHandle.Invalidate();
	AppliedEquipmentStats.Reset();
	EquipmentAbilitySystem.Reset();
}

bool UPDInventoryComponent::GetEquipmentItemForAbility(const UGameplayAbility* Ability, FPDItemInstance& OutItem) const
{
	OutItem = FPDItemInstance();
	const UPDAbilitySystemComponent* ASC = EquipmentAbilitySystem.Get();
	if (!Ability || !ASC) return false;
	for (const FPDEquipmentGrant& Grant : EquipmentGrants)
	{
		for (FGameplayAbilitySpecHandle Handle : Grant.Abilities)
		{
			const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(Handle);
			if (Spec && Spec->GetAbilityInstances().Contains(Ability))
			{
				if (const FPDItemInstance* Item = State.Equipment.FindByInstanceId(Grant.InstanceId))
				{
					OutItem = *Item;
					return true;
				}
			}
		}
	}
	return false;
}

void UPDInventoryComponent::RefreshEquipmentEffects(bool bRestartPassives)
{
	if (!HasServerAuthority()) return;
	if (bRefreshingEquipment) { bEquipmentRefreshPending = true; return; }
	TGuardValue<bool> Guard(bRefreshingEquipment, true);
	do
	{
		bEquipmentRefreshPending = false;
		UPDAbilitySystemComponent* ASC = GetAbilitySystem();
		const UPDItemCatalog* Catalog = GetCatalog();
		if (EquipmentAbilitySystem.Get() != ASC) ClearEquipmentEffects();
		if (!ASC || !Catalog || !ASC->GetAvatarActor()) { ClearEquipmentEffects(); return; }
		EquipmentAbilitySystem = ASC;
		RefreshOverweightEffect(*ASC);
		TMap<FGuid, const UPDItemDefinition*> Desired;
		TArray<FPDEquipmentStatModifier> Stats;
		for (const FPDItemContainerEntry& Entry : State.Equipment.GetEntries())
		{
			const UPDItemDefinition* Definition = Catalog->FindDefinition(Entry.Item.ItemId);
			const UPDItemEquipmentTrait* Trait = Definition ? Definition->FindTrait<UPDItemEquipmentTrait>() : nullptr;
			if (!Trait) continue;
			Desired.Add(Entry.Item.InstanceId, Definition);
			for (const FPDEquipmentStatModifier& Mod : Trait->StatModifiers)
			{
				FPDEquipmentStatModifier* Existing = Stats.FindByPredicate([&Mod](const FPDEquipmentStatModifier& Candidate)
				{
					return Candidate.Attribute == Mod.Attribute && Candidate.Operation == Mod.Operation;
				});
				if (!Existing) Stats.Add(Mod);
				else if (Mod.Operation == EGameplayModOp::Additive) Existing->Magnitude += Mod.Magnitude;
				else Existing->Magnitude *= Mod.Magnitude;
			}
		}
		const bool bStatEffectActive = ASC->GetActiveGameplayEffect(EquipmentStatHandle) != nullptr;
		if (Stats != AppliedEquipmentStats || (!Stats.IsEmpty() && !bStatEffectActive))
		{
			// Identity values first, then the worn totals. An applied effect only gets new values, so two
			// effects never coexist and MaxHealth changes once.
			TMap<FGameplayTag, float> Magnitudes;
			for (const FGameplayAttribute& Attribute : UPDGE_EquipmentStats::GetSupportedAttributes())
			{
				Magnitudes.Add(UPDGE_EquipmentStats::GetMagnitudeTag(Attribute, EGameplayModOp::Additive), 0.0f);
				Magnitudes.Add(UPDGE_EquipmentStats::GetMagnitudeTag(Attribute, EGameplayModOp::Multiplicitive), 1.0f);
			}
			for (const FPDEquipmentStatModifier& Mod : Stats)
			{
				const FGameplayTag Tag = UPDGE_EquipmentStats::GetMagnitudeTag(Mod.Attribute, Mod.Operation);
				if (Tag.IsValid()) Magnitudes.Add(Tag, Mod.Magnitude);
			}
			if (Stats.IsEmpty())
			{
				ASC->RemoveActiveGameplayEffect(EquipmentStatHandle);
				EquipmentStatHandle.Invalidate();
			}
			else if (bStatEffectActive)
			{
				ASC->UpdateActiveGameplayEffectSetByCallerMagnitudes(EquipmentStatHandle, Magnitudes);
			}
			else
			{
				FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
				Context.AddSourceObject(this);
				FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UPDGE_EquipmentStats::StaticClass(), 1.0f, Context);
				if (!Spec.IsValid()) { UE_LOG(LogPDEquipment, Error, TEXT("Equipment stat spec creation failed.")); return; }
				for (const TPair<FGameplayTag, float>& Magnitude : Magnitudes) Spec.Data->SetSetByCallerMagnitude(Magnitude.Key, Magnitude.Value);
				EquipmentStatHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
				if (!EquipmentStatHandle.IsValid()) { UE_LOG(LogPDEquipment, Error, TEXT("Equipment stat effect was rejected.")); return; }
			}
			AppliedEquipmentStats = Stats;
		}
		for (int32 Index = EquipmentGrants.Num() - 1; Index >= 0; --Index)
		{
			FPDEquipmentGrant& Grant = EquipmentGrants[Index];
			bool bValid = Desired.FindRef(Grant.InstanceId) == Grant.Definition;
			for (FActiveGameplayEffectHandle Handle : Grant.Effects) bValid &= ASC->GetActiveGameplayEffect(Handle) != nullptr;
			for (FGameplayAbilitySpecHandle Handle : Grant.Abilities)
			{
				const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(Handle);
				// An ended/canceled passive still belongs to this item. Ordinary inventory changes
				// must not grant or activate it again; only ASC/avatar lifecycle resets restart it.
				bValid &= Spec && (!bRestartPassives || Spec->IsActive());
			}
			if (!bValid) { RevokeEquipmentGrant(Grant); EquipmentGrants.RemoveAt(Index); }
		}
		for (const TPair<FGuid, const UPDItemDefinition*>& Pair : Desired)
		{
			if (EquipmentGrants.ContainsByPredicate([&Pair](const FPDEquipmentGrant& Grant) { return Grant.InstanceId == Pair.Key; })) continue;
			const UPDItemEquipmentTrait* Trait = Pair.Value->FindTrait<UPDItemEquipmentTrait>();
			FPDEquipmentGrant Grant;
			Grant.InstanceId = Pair.Key;
			Grant.Definition = const_cast<UPDItemDefinition*>(Pair.Value);
			bool bComplete = true;
			for (const FPDGameplayEffectRecipeStruct& Recipe : Trait->EquippedEffects)
			{
				FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
				Context.AddSourceObject(Grant.Definition);
				FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(Recipe.EffectClass, Recipe.EffectLevel, Context);
				if (!Spec.IsValid()) { bComplete = false; break; }
				Spec.Data->DynamicGrantedTags.AppendTags(Recipe.DynamicGrantedTags);
				for (const FPDSetByCallerValueStruct& Value : Recipe.SetByCallers) Spec.Data->SetSetByCallerMagnitude(Value.DataTag, Value.Magnitude);
				const FActiveGameplayEffectHandle Handle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
				if (!Handle.IsValid()) { bComplete = false; break; }
				Grant.Effects.Add(Handle);
			}
			if (bComplete)
			{
				const int32 GrantIndex = EquipmentGrants.Add(MoveTemp(Grant));
				for (TSubclassOf<UGameplayAbility> Ability : Trait->PassiveAbilities)
				{
					const FGameplayAbilitySpecHandle Handle = ASC->GiveAbility(FGameplayAbilitySpec(Ability, 1, INDEX_NONE, EquipmentGrants[GrantIndex].Definition));
					EquipmentGrants[GrantIndex].Abilities.Add(Handle);
					if (!Handle.IsValid() || !ASC->TryActivateAbility(Handle)) { bComplete = false; break; }
				}
				if (!bComplete)
				{
					RevokeEquipmentGrant(EquipmentGrants[GrantIndex]);
					EquipmentGrants.RemoveAt(GrantIndex);
					UE_LOG(LogPDEquipment, Error, TEXT("Equipment passive activation failed for %s."), *Pair.Value->ItemId.ToString());
				}
			}
			else { RevokeEquipmentGrant(Grant); UE_LOG(LogPDEquipment, Error, TEXT("Equipment grants failed for %s."), *Pair.Value->ItemId.ToString()); }
		}
	} while (bEquipmentRefreshPending);
}

float UPDInventoryComponent::GetCarryWeightSpeedScale() const
{
	const UPDItemCatalog* Catalog = GetCatalog();
	if (!Catalog || !State.Container.IsOverweight(*Catalog))
	{
		return 1.0f;
	}
	const float ExcessRatio = State.Container.GetTotalWeight(*Catalog) / State.Container.GetMaxWeight() - 1.0f;
	const float MinSpeedExcessRatio = FMath::Max(OverweightMinSpeedWeightRatio - 1.0f, UE_KINDA_SMALL_NUMBER);
	return FMath::Lerp(OverweightStartSpeedScale, OverweightMinSpeedScale, FMath::Clamp(ExcessRatio / MinSpeedExcessRatio, 0.0f, 1.0f));
}

void UPDInventoryComponent::RefreshOverweightEffect(UPDAbilitySystemComponent& ASC)
{
	const float Scale = GetCarryWeightSpeedScale();
	const bool bActive = ASC.GetActiveGameplayEffect(OverweightHandle) != nullptr;
	if (Scale >= 1.0f)
	{
		if (bActive) ASC.RemoveActiveGameplayEffect(OverweightHandle);
		OverweightHandle.Invalidate();
	}
	else if (!bActive)
	{
		FGameplayEffectContextHandle Context = ASC.MakeEffectContext();
		Context.AddSourceObject(this);
		const FGameplayEffectSpecHandle Spec = ASC.MakeOutgoingSpec(UPDGE_MoveSpeedMultiplier::StaticClass(), 1.0f, Context);
		if (!Spec.IsValid()) return;
		Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_MoveSpeed_Multiplier, Scale);
		OverweightHandle = ASC.ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	}
	else if (!FMath::IsNearlyEqual(Scale, AppliedOverweightScale))
	{
		ASC.UpdateActiveGameplayEffectSetByCallerMagnitude(OverweightHandle, TAG_PD_Data_MoveSpeed_Multiplier, Scale);
	}
	AppliedOverweightScale = Scale;
}

void UPDInventoryComponent::RefreshEquipmentVisuals() const
{
	const APDCharacterBase* Body = GetCharacter();
	if (UPDEquipmentVisualComponent* Visual = (HasServerAuthority() && Body) ? Body->GetEquipmentVisualComponent() : nullptr)
	{
		Visual->ServerShowEquipment(State.Equipment);
	}
}

void UPDInventoryComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearEquipmentEffects();
	Super::EndPlay(EndPlayReason);
}
