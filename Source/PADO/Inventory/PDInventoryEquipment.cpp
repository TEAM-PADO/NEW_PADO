#include "PADO/Inventory/PDInventoryComponent.h"

#include "Abilities/GameplayAbility.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_EquipmentStats.h"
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
	const APDPlayerState* Player = Cast<APDPlayerState>(GetOwner());
	if (APDCharacterBase* Body = Player ? Cast<APDCharacterBase>(Player->GetPawn()) : nullptr) Body->CancelTimedActions();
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

int32 UPDInventoryComponent::GetBackpackSlotCapacity() const
{
	return State.BaseSlotCapacity > 0 ? FMath::Max(0, GetSlotCapacity() - State.BaseSlotCapacity) : 0;
}

bool UPDInventoryComponent::IsBackpackEmpty() const
{
	return State.BaseSlotCapacity <= 0 || !State.Container.GetEntries().ContainsByPredicate([this](const FPDItemContainerEntry& Entry)
	{
		return Entry.SlotIndex >= State.BaseSlotCapacity;
	});
}

EPDItemContainerResult UPDInventoryComponent::PlanEquipmentStorage(
	FPDInventoryReplicatedState& Plan, const UPDItemCatalog& Catalog, bool bCheckRemoval, TArray<FPDItemInstance>* OutOverflow) const
{
	for (const FPDItemContainerEntry& Entry : Plan.Equipment.GetEntries())
	{
		if (!CanEquipToSlot(Entry.Item, Entry.SlotIndex)) return EPDItemContainerResult::InvalidRequest;
	}
	const FPDItemInstance* OldBag = State.Equipment.FindBySlot(BackpackSlot);
	const FPDItemInstance* NewBag = Plan.Equipment.FindBySlot(BackpackSlot);
	const bool bChanged = (OldBag ? OldBag->InstanceId : FGuid()) != (NewBag ? NewBag->InstanceId : FGuid());
	if (bCheckRemoval && !OutOverflow && bChanged && OldBag && !IsBackpackEmpty()) return EPDItemContainerResult::ContainerNotEmpty;
	const UPDItemDefinition* Definition = NewBag ? Catalog.FindDefinition(NewBag->ItemId) : nullptr;
	const UPDItemContainerTrait* Container = Definition ? Definition->FindTrait<UPDItemContainerTrait>() : nullptr;
	const int32 AddedSlots = Container ? Container->SlotCapacity : 0;
	const float AddedWeight = Container ? Container->AdditionalMaxWeight : 0.0f;
	const int64 Slots = Plan.BaseSlotCapacity > 0 ? int64(Plan.BaseSlotCapacity) + AddedSlots : 0;
	const float Weight = Plan.BaseMaxWeight > 0.0f ? Plan.BaseMaxWeight + AddedWeight : 0.0f;
	if (Slots > MAX_int32 || !FMath::IsFinite(Weight)) return EPDItemContainerResult::InvalidRequest;
	FPDItemContainer Resized(int32(Slots), Weight);
	FString Error;
	TArray<FPDItemContainerEntry> Kept = Plan.Container.GetEntries();
	TArray<FPDItemInstance> Overflow;
	if (OutOverflow && bCheckRemoval && bChanged && Slots > 0 && Slots < State.Container.GetSlotCapacity())
	{
		Kept.Sort([](const FPDItemContainerEntry& A, const FPDItemContainerEntry& B) { return A.SlotIndex < B.SlotIndex; });
		// Keep an unequipped/swapped-out bag itself in the inventory, reserving one slot for it.
		const int32 BagIndex = OldBag ? Kept.IndexOfByPredicate([OldBag](const FPDItemContainerEntry& Entry)
			{ return Entry.Item.InstanceId == OldBag->InstanceId; }) : INDEX_NONE;
		if (BagIndex >= Slots)
		{
			const FPDItemContainerEntry BagEntry = Kept[BagIndex];
			Kept.RemoveAt(BagIndex);
			Kept.Insert(BagEntry, int32(Slots) - 1);
		}
		for (int32 Index = Kept.Num() - 1; Index >= Slots; --Index) Overflow.Add(Kept[Index].Item);
		Kept.SetNum(FMath::Min(Kept.Num(), int32(Slots)));
		// Compact holes before discarding anything. Each stack retains its instance and loaded ammo.
		for (int32 Index = 0; Index < Kept.Num(); ++Index) Kept[Index].SlotIndex = Index;
	}
	if (!Resized.TryRestore(Kept, Catalog, Error)) return EPDItemContainerResult::NotEnoughSlots;
	// Restore intentionally preserves overweight saved items; live equipment mutations must fit.
	if (bCheckRemoval && Weight > 0.0f && Resized.GetTotalWeight(Catalog) > Weight + KINDA_SMALL_NUMBER)
	{
		return EPDItemContainerResult::OverWeight;
	}
	if (OutOverflow) *OutOverflow = MoveTemp(Overflow);
	Plan.Container = MoveTemp(Resized);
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
	if (UPDAbilitySystemComponent* ASC = EquipmentAbilitySystem.Get()) ASC->RemoveActiveGameplayEffect(EquipmentStatHandle);
	EquipmentStatHandle.Invalidate();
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
		APDPlayerState* Player = Cast<APDPlayerState>(GetOwner());
		UPDAbilitySystemComponent* ASC = Player ? Player->GetPDAbilitySystemComponent() : nullptr;
		const UPDItemCatalog* Catalog = GetCatalog();
		if (EquipmentAbilitySystem.Get() != ASC) ClearEquipmentEffects();
		if (!ASC || !Catalog || !ASC->GetAvatarActor()) { ClearEquipmentEffects(); return; }
		EquipmentAbilitySystem = ASC;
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
		if (Stats != AppliedEquipmentStats || (!Stats.IsEmpty() && !ASC->GetActiveGameplayEffect(EquipmentStatHandle)))
		{
			const float PreviousBaseHealth = ASC->GetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute());
			FActiveGameplayEffectHandle NewHandle;
			if (!Stats.IsEmpty())
			{
				FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
				Context.AddSourceObject(this);
				FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UPDGE_EquipmentStats::StaticClass(), 1.0f, Context);
				if (!Spec.IsValid()) { UE_LOG(LogPDEquipment, Error, TEXT("Equipment stat spec creation failed.")); return; }
				for (const FGameplayAttribute& Attribute : UPDGE_EquipmentStats::GetSupportedAttributes())
				{
					Spec.Data->SetSetByCallerMagnitude(UPDGE_EquipmentStats::MakeMagnitudeName(Attribute, EGameplayModOp::Additive), 0.0f);
					Spec.Data->SetSetByCallerMagnitude(UPDGE_EquipmentStats::MakeMagnitudeName(Attribute, EGameplayModOp::Multiplicitive), 1.0f);
				}
				for (const FPDEquipmentStatModifier& Mod : Stats) Spec.Data->SetSetByCallerMagnitude(UPDGE_EquipmentStats::MakeMagnitudeName(Mod.Attribute, Mod.Operation), Mod.Magnitude);
				// Install the replacement first so MaxHealth does not transiently lose all equipment bonuses.
				NewHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
				if (!NewHandle.IsValid()) { UE_LOG(LogPDEquipment, Error, TEXT("Equipment stat effect was rejected.")); return; }
			}
			ASC->RemoveActiveGameplayEffect(EquipmentStatHandle);
			EquipmentStatHandle = NewHandle;
			AppliedEquipmentStats = Stats;
			// Two aggregate effects coexist briefly during replacement. Preserve health against that temporary clamp.
			ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), PreviousBaseHealth);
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

void UPDInventoryComponent::RefreshEquipmentVisuals() const
{
	const APDPlayerState* Player = Cast<APDPlayerState>(GetOwner());
	const APDCharacterBase* Body = Player ? Cast<APDCharacterBase>(Player->GetPawn()) : nullptr;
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
