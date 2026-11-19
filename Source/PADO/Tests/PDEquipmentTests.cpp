#include "PADO/Tests/PDEquipmentTestTypes.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"

UPDEquipmentTestPassive::UPDEquipmentTestPassive()
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
}
void UPDEquipmentTestPassive::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	// Remain active until the exact equipment instance revokes this spec.
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}
UPDEquipmentTestEffect::UPDEquipmentTestEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	FGameplayModifierInfo& Mod = Modifiers.AddDefaulted_GetRef();
	Mod.Attribute = UPDMovementAttributeSet::GetMoveSpeedAttribute();
	Mod.ModifierOp = EGameplayModOp::Additive;
	Mod.ModifierMagnitude = FScalableFloat(10.0f);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "NativeGameplayTags.h"
#include "PADO/Tests/PDTestWorldUtils.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/Core/Station/PDStationGameState.h"
#include "PADO/Inventory/Loot/PDLootContainerComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "UObject/UnrealType.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "EngineUtils.h"
#include "PADO/Item/Trait/PDItemContainerTrait.h"
#include "PADO/Item/Trait/PDItemEquipmentVisualTrait.h"
#include "PADO/Item/Component/PDEquipmentVisualComponent.h"
#include "PADO/Inventory/Loot/PDCorpseLootComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "UI/Inventory/PDEquipmentPanelWidget.h"
#include "UI/Inventory/PDEquipmentSlotWidget.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"

namespace PDEquipmentTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(HelmetId, "Item.Id.Test.Equipment.Helmet");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(VestId, "Item.Id.Test.Equipment.Vest");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(BagId, "Item.Id.Test.Equipment.Backpack");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(SmallBagId, "Item.Id.Test.Equipment.SmallBackpack");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(WeaponId, "Item.Id.Weapon.EquipmentTest");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(CargoId, "Item.Id.Test.Equipment.Cargo");
	UPDItemDefinition* Definition(FGameplayTag Id, EPDEquipmentType Type)
	{
		UPDItemDefinition* Def = NewObject<UPDItemDefinition>();
		Def->ItemId = Id;
		Def->Weight = 1.0f;
		Def->Presentation.StaticMesh = NewObject<UStaticMesh>(Def);
		if (Type != EPDEquipmentType::None)
		{
			UPDItemEquipmentTrait* Trait = NewObject<UPDItemEquipmentTrait>(Def);
			Trait->SlotType = Type;
			Def->Traits.Add(Trait);
		}
		return Def;
	}
	void Stat(UPDItemDefinition* Def, FGameplayAttribute Attribute, float Value, EGameplayModOp::Type Op = EGameplayModOp::Additive)
	{
		UPDItemEquipmentTrait* Trait = const_cast<UPDItemEquipmentTrait*>(Def->FindTrait<UPDItemEquipmentTrait>());
		FPDEquipmentStatModifier& Mod = Trait->StatModifiers.AddDefaulted_GetRef();
		Mod.Attribute = Attribute;
		Mod.Operation = Op;
		Mod.Magnitude = Value;
	}
	struct FFixture
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
		UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Body);
		UPDAbilitySystemComponent* ASC = Body->GetPDAbilitySystemComponent();
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
		UPDItemDefinition* Helmet = Definition(HelmetId, EPDEquipmentType::Headwear);
		UPDItemDefinition* Vest = Definition(VestId, EPDEquipmentType::BodyArmor);
		UPDItemDefinition* Bag = Definition(BagId, EPDEquipmentType::Backpack);
		FString Error;
		FFixture(float MaxHealthBonus = 25.0f)
		{
			Stat(Helmet, UPDHealthAttributeSet::GetMaxHealthAttribute(), MaxHealthBonus);
			Stat(Helmet, UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), 1.0f);
			Stat(Vest, UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), 1.0f);
			UPDItemEquipmentTrait* HelmetTrait = const_cast<UPDItemEquipmentTrait*>(Helmet->FindTrait<UPDItemEquipmentTrait>());
			HelmetTrait->PassiveAbilities.Add(UPDEquipmentTestPassive::StaticClass());
			HelmetTrait->EquippedEffects.AddDefaulted_GetRef().EffectClass = UPDEquipmentTestEffect::StaticClass();
			UPDItemContainerTrait* Container = NewObject<UPDItemContainerTrait>(Bag);
			Container->SlotCapacity = 4;
			Container->AdditionalMaxWeight = 10.0f;
			Bag->Traits.Add(Container);
			check(Catalog->Initialize({ Helmet, Vest, Bag, Definition(WeaponId, EPDEquipmentType::Weapon), Definition(CargoId, EPDEquipmentType::None) }, Error));
			Inventory->SetCatalogOverride(Catalog);
		}
		~FFixture() { PDTestWorldUtils::DestroyTestWorld(World); }
		int32 Add(FGameplayTag Id)
		{
			FPDItemInstance Item = FPDItemInstance::MakeNew(Id, 1);
			check(Inventory->ServerAddItem(Item) == EPDItemContainerResult::Success);
			int32 Slot = INDEX_NONE;
			Inventory->GetContainer().FindByInstanceId(Item.InstanceId, &Slot);
			return Slot;
		}
		FPDInventoryCommandResult Equip(int32 From, int32 To)
		{
			FPDInventoryCommand Command;
			Command.Type = EPDInventoryCommandType::Equip;
			Command.SourceSlot = From;
			const FPDItemInstance* Item = Inventory->GetContainer().FindBySlot(From);
			Command.ExpectedSourceId = Item->InstanceId;
			Command.ExpectedSourceQuantity = Item->Quantity;
			Command.TargetSlot = To;
			FPDItemInstance Target;
			if (Inventory->GetEquippedItem(To, Target)) Command.ExpectedTargetId = Target.InstanceId;
			return Inventory->ServerExecuteCommand(Command);
		}
		FPDInventoryCommand FromEquipment(EPDInventoryCommandType Type, int32 From)
		{
			FPDInventoryCommand Command;
			Command.Type = Type;
			Command.SourceSlot = From;
			const FPDItemInstance* Item = Inventory->GetEquipment().FindBySlot(From);
			Command.ExpectedSourceId = Item->InstanceId;
			Command.ExpectedSourceQuantity = Item->Quantity;
			return Command;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentStatsTest, "PADO.Inventory.Equipment.CommonStatsAndPassives",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentStatsTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FFixture F;
	const int32 HelmetSlot = F.Add(HelmetId);
	TestEqual(TEXT("Wrong equipment category rejected"), F.Equip(HelmetSlot, 0).Status, EPDInventoryCommandStatus::Rejected);
	TestEqual(TEXT("Helmet equipped"), F.Equip(HelmetSlot, 2).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Wearable does not select the hand"), F.Inventory->GetSelectedEquipmentSlot(), INDEX_NONE);
	TestFalse(TEXT("Wearable cannot be drawn through selection RPC"), F.Inventory->ServerSelectEquipmentSlot(2));
	TestEqual(TEXT("MaxHealth bonus applies"), F.ASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute()), 125.0f);
	TestEqual(TEXT("Helmet grade applies"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetHeadArmorGradeAttribute()), 1.0f);
	FGameplayAbilitySpecHandle PassiveHandle;
	for (const FGameplayAbilitySpec& Spec : F.ASC->GetActivatableAbilities())
	{
		if (Spec.Ability->GetClass() == UPDEquipmentTestPassive::StaticClass())
		{
			PassiveHandle = Spec.Handle;
			FPDItemInstance SourceItem;
			TestTrue(TEXT("Passive resolves its exact source instance"), F.Inventory->GetEquipmentItemForAbility(Spec.GetPrimaryInstance(), SourceItem));
			TestEqual(TEXT("Passive source is the equipped helmet"), SourceItem.ItemId, FGameplayTag(HelmetId));
		}
	}
	const int32 Effects = F.ASC->GetActiveEffects(FGameplayEffectQuery()).Num();
	const int32 Abilities = F.ASC->GetActivatableAbilities().Num();
	F.Inventory->RefreshEquipmentEffects();
	F.Add(CargoId);
	TestEqual(TEXT("Unrelated changes do not duplicate effects"), F.ASC->GetActiveEffects(FGameplayEffectQuery()).Num(), Effects);
	TestEqual(TEXT("Unrelated changes do not duplicate passives"), F.ASC->GetActivatableAbilities().Num(), Abilities);
	F.ASC->CancelAbilityHandle(PassiveHandle);
	F.Add(CargoId);
	const FGameplayAbilitySpec* EndedPassive = F.ASC->FindAbilitySpecFromHandle(PassiveHandle);
	TestTrue(TEXT("Ended passive keeps its original grant without restarting on cargo changes"), EndedPassive && !EndedPassive->IsActive());
	TestEqual(TEXT("Vest equipped through same operation"), F.Equip(F.Add(VestId), 3).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Vest grade applies to the body only"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetBodyArmorGradeAttribute()), 1.0f);
	TestEqual(TEXT("Vest does not add to the helmet grade"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetHeadArmorGradeAttribute()), 1.0f);
	ATPSCharacterBase* Attacker = PDCharacterTestUtils::SpawnPlayerCharacter(F.World, FVector(500, 0, 0));
	UPDGE_Damage::ApplyDamage(*Attacker->GetAbilitySystemComponent(), *F.ASC, 20.0f, Attacker);
	TestEqual(TEXT("Partless damage uses the vest grade (20 / 2^1)"), F.ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 90.0f);
	Cast<APDPlayerState>(F.Inventory->GetOwner())->ResetForRespawn();
	bool bPassiveRestarted = false;
	for (const FGameplayAbilitySpec& Spec : F.ASC->GetActivatableAbilities())
	{
		if (Spec.Ability->GetClass() == UPDEquipmentTestPassive::StaticClass()) bPassiveRestarted |= Spec.IsActive();
	}
	TestTrue(TEXT("Lifecycle reset restarts the equipped passive"), bPassiveRestarted);
	TestEqual(TEXT("Unequip removes only the helmet"), F.Inventory->ServerExecuteCommand(F.FromEquipment(EPDInventoryCommandType::Unequip, 2)).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Vest grade remains"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetBodyArmorGradeAttribute()), 1.0f);
	TestEqual(TEXT("Helmet grade removed"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetHeadArmorGradeAttribute()), 0.0f);
	TestEqual(TEXT("Helmet passive revoked"), F.ASC->GetActivatableAbilities().Num(), Abilities - 1);
	TestEqual(TEXT("Helmet direct effect removed"), F.ASC->GetNumericAttribute(UPDMovementAttributeSet::GetMoveSpeedAttribute()), 500.0f);
	Cast<APDPlayerState>(F.Inventory->GetOwner())->ResetForRespawn();
	TestEqual(TEXT("Remaining equipment restored after effect reset"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetBodyArmorGradeAttribute()), 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentHealthTest, "PADO.Inventory.Equipment.StatReplacementPreservesHealth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentHealthTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FFixture F(-25.0f);
	F.Equip(F.Add(HelmetId), 2);
	TestEqual(TEXT("Reduced max health clamps once"), F.ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 75.0f);
	F.Equip(F.Add(VestId), 3);
	TestEqual(TEXT("Unrelated stat replacement does not lose health"), F.ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 75.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentGroundPickupTest, "PADO.Inventory.Equipment.GroundPickup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentGroundPickupTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FFixture F;
	const auto Spawn = [&](const FPDItemInstance& Item)
	{
		return APDWorldItemActor::SpawnFromInstance(F.World, APDWorldItemActor::StaticClass(),
			F.Catalog->FindDefinition(Item.ItemId), Item, FTransform(F.Body->GetActorLocation()));
	};
	auto* Interaction = F.Body->GetInteractionComponent();
	const FGameplayTag Wearables[] = {HelmetId, VestId, BagId};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Wearables); ++Index)
	{
		const auto Item = FPDItemInstance::MakeNew(Wearables[Index], 1);
		auto* Ground = Spawn(Item);
		if (!TestNotNull(TEXT("Wearable is spawned on the ground"), Ground)) return false;
		TestTrue(TEXT("Player picks up the wearable"), Interaction->InteractWithTarget(Ground, nullptr));
		FPDItemInstance Worn;
		TestTrue(TEXT("Wearable goes directly into its own slot"), F.Inventory->GetEquippedItem(Index + 2, Worn));
		TestEqual(TEXT("Wearing preserves item identity"), Worn.InstanceId, Item.InstanceId);
		TestTrue(TEXT("Successful pickup removes the world actor"), Ground->IsActorBeingDestroyed());
	}
	TestTrue(TEXT("Direct wear skips the bag"), F.Inventory->GetContainer().IsEmpty());
	TestEqual(TEXT("Wearing never selects a weapon slot"), F.Inventory->GetSelectedEquipmentSlot(), INDEX_NONE);
	TestEqual(TEXT("Picking up a backpack immediately increases carry capacity"), F.Inventory->GetBackpackSlotCapacity(), 4);
	TestEqual(TEXT("Picking up a helmet applies its stats"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetHeadArmorGradeAttribute()), 1.0f);
	const auto Spare = FPDItemInstance::MakeNew(BagId, 1);
	auto* Ground = Spawn(Spare);
	if (!TestNotNull(TEXT("Spare backpack spawned"), Ground)) return false;
	TestTrue(TEXT("Occupied slot falls back to the bag"), Interaction->InteractWithTarget(Ground, nullptr));
	TestNotNull(TEXT("Spare backpack stays in the bag"), F.Inventory->GetContainer().FindByInstanceId(Spare.InstanceId));
	for (int32 Slot = 1; Slot < F.Inventory->GetSlotCapacity(); ++Slot) F.Add(CargoId);
	const auto Rejected = FPDItemInstance::MakeNew(VestId, 1);
	Ground = Spawn(Rejected);
	if (!TestNotNull(TEXT("Spare vest spawned"), Ground)) return false;
	const int32 Before = F.Inventory->GetRevision();
	TestFalse(TEXT("A full bag and occupied slot reject the pickup"), Interaction->InteractWithTarget(Ground, nullptr));
	TestTrue(TEXT("Rejected item is still on the floor"), Ground->CanBePickedUp() && Ground->GetItemInstance() == Rejected);
	TestEqual(TEXT("Failed pickup does not replace equipment or mutate the bag"), F.Inventory->GetRevision(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentContainerTest, "PADO.Inventory.Equipment.WornContainerAndRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentContainerTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FFixture F;
	TestEqual(TEXT("Backpack equips"), F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Base storage preserved"), F.Inventory->GetBaseSlotCapacity(), 8);
	TestEqual(TEXT("Additional backpack section"), F.Inventory->GetBackpackSlotCapacity(), 4);
	TestEqual(TEXT("Combined carry limit"), F.Inventory->GetMaxWeight(), 30.0f);
	for (int32 Index = 0; Index < 9; ++Index) F.Add(CargoId);
	TestFalse(TEXT("Backpack holds overflow item"), F.Inventory->IsBackpackEmpty());
	const FPDPersonalItemSnapshot Snapshot = F.Inventory->MakeSnapshot();
	TestTrue(TEXT("Expanded snapshot valid"), F.Inventory->ValidateSnapshot(Snapshot, F.Error));
	const FPDInventoryCommand Remove = F.FromEquipment(EPDInventoryCommandType::Unequip, UPDInventoryComponent::BackpackSlot);
	ATPSCharacterBase* Other = PDCharacterTestUtils::SpawnPlayerCharacter(F.World, FVector(500, 0, 0));
	UPDInventoryComponent* Restored = UPDInventoryComponent::FindForPawn(Other);
	Restored->SetCatalogOverride(F.Catalog);
	TestTrue(TEXT("Fresh PlayerState restores expanded inventory"), Restored->ServerApplySnapshot(Snapshot, F.Error));
	TestEqual(TEXT("Stored GUID in added section preserved"), Restored->GetContainer().FindBySlot(8)->InstanceId, F.Inventory->GetContainer().FindBySlot(8)->InstanceId);
	TestEqual(TEXT("Restored capacity derives from equipped bag"), Restored->GetSlotCapacity(), 12);
	FPDPersonalItemSnapshot Bad = Snapshot;
	Bad.Equipment[0].SlotIndex = 2;
	TestFalse(TEXT("Wrong equipment category rejected on restore"), Restored->ServerApplySnapshot(Bad, F.Error));
	FPDItemInstance Removed;
	F.Inventory->ServerRemoveFromSlot(8, 1, Removed);
	F.Inventory->ServerRemoveFromSlot(0, 1, Removed);
	TestEqual(TEXT("Empty backpack can be removed"), F.Inventory->ServerExecuteCommand(Remove).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Additional section closes"), F.Inventory->GetBackpackSlotCapacity(), 0);
	TestEqual(TEXT("Base weight restored"), F.Inventory->GetMaxWeight(), 20.0f);
	FPDPersonalItemSnapshot Legacy;
	Legacy.Version = 1;
	TestTrue(TEXT("Legacy weapon-only snapshot accepted"), Restored->ServerApplySnapshot(Legacy, F.Error));
	TestEqual(TEXT("New snapshots use current version"), Restored->MakeSnapshot().Version, FPDPersonalItemSnapshot::CurrentVersion);
	return true;
}

/** Real world drops, stable IDs, compaction, swaps and rollback at the bag-drop failure boundary. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDBackpackOverflowTest, "PADO.Inventory.Equipment.BackpackOverflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDBackpackOverflowTest::RunTest(const FString&)
{
	using namespace PDEquipmentTests;
	const auto WorldItems = [](UWorld* World)
	{
		TArray<APDWorldItemActor*> Items;
		for (TActorIterator<APDWorldItemActor> It(World); It; ++It)
			if (IsValid(*It) && !It->IsActorBeingDestroyed()) Items.Add(*It);
		return Items;
	};
	{
		FFixture F;
		F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
		for (int32 Index = 0; Index < 12; ++Index) F.Add(CargoId);
		const FPDPersonalItemSnapshot Before = F.Inventory->MakeSnapshot();
		const FGuid BagGuid = F.Inventory->GetEquipment().FindBySlot(UPDInventoryComponent::BackpackSlot)->InstanceId;
		const int32 Revision = F.Inventory->GetRevision();
		const FPDInventoryCommand Remove = F.FromEquipment(EPDInventoryCommandType::Unequip, UPDInventoryComponent::BackpackSlot);
		TestEqual(TEXT("Full bag unequips and spills excess"), F.Inventory->ServerExecuteCommand(Remove).Status, EPDInventoryCommandStatus::Applied);
		TestEqual(TEXT("One atomic inventory revision"), F.Inventory->GetRevision(), Revision + 1);
		TestEqual(TEXT("Bag itself occupies a remaining slot"), F.Inventory->GetContainer().GetUsedSlotCount(), 8);
		TestNotNull(TEXT("Removed bag stays in inventory"), F.Inventory->GetContainer().FindByInstanceId(BagGuid));
		TestEqual(TEXT("Seven cargo stacks retained"), F.Inventory->CountByItemId(CargoId), 7);
		const TArray<APDWorldItemActor*> Drops = WorldItems(F.World);
		TestEqual(TEXT("Five excess stacks appear on the ground"), Drops.Num(), 5);
		TSet<FGuid> DroppedIds;
		for (APDWorldItemActor* Drop : Drops) DroppedIds.Add(Drop->GetItemInstance().InstanceId);
		for (int32 Index = 0; Index < Before.Inventory.Num(); ++Index)
		{
			const FGuid Id = Before.Inventory[Index].Item.InstanceId;
			TestTrue(TEXT("Every original instance is kept or dropped exactly once"),
				(F.Inventory->GetContainer().FindByInstanceId(Id) != nullptr) != DroppedIds.Contains(Id));
			TestEqual(TEXT("Highest original slots spill first"), DroppedIds.Contains(Id), Index >= 7);
		}
		TestTrue(TEXT("Post-spill snapshot remains valid"), F.Inventory->ValidateSnapshot(F.Inventory->MakeSnapshot(), F.Error));
	}
	{
		FFixture F;
		F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
		for (int32 Index = 0; Index < 9; ++Index) F.Add(CargoId);
		FPDItemInstance Removed;
		F.Inventory->ServerRemoveFromSlot(0, 1, Removed);
		F.Inventory->ServerRemoveFromSlot(1, 1, Removed);
		TestEqual(TEXT("High slot item compacts into holes without a drop"), F.Inventory->ServerExecuteCommand(
			F.FromEquipment(EPDInventoryCommandType::Unequip, UPDInventoryComponent::BackpackSlot)).Status, EPDInventoryCommandStatus::Applied);
		TestEqual(TEXT("Holes prevent unnecessary spills"), WorldItems(F.World).Num(), 0);
		TestEqual(TEXT("All seven cargo stacks remain"), F.Inventory->CountByItemId(CargoId), 7);
	}
	{
		FFixture F;
		F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
		for (int32 Index = 0; Index < 12; ++Index) F.Add(CargoId);
		const int32 Revision = F.Inventory->GetRevision();
		const FPDInventoryDropHandler Fail = FPDInventoryDropHandler::CreateLambda([](const FPDItemInstance&) { return false; });
		TestEqual(TEXT("Bag drop failure rejects the entire spill"), F.Inventory->ServerExecuteCommand(
			F.FromEquipment(EPDInventoryCommandType::DropEquipment, UPDInventoryComponent::BackpackSlot), Fail).Status, EPDInventoryCommandStatus::DropFailed);
		TestEqual(TEXT("Rollback removes already spawned cargo"), WorldItems(F.World).Num(), 0);
		TestEqual(TEXT("Failure preserves all cargo"), F.Inventory->CountByItemId(CargoId), 12);
		TestEqual(TEXT("Failure preserves revision"), F.Inventory->GetRevision(), Revision);
		TestNotNull(TEXT("Failure preserves worn bag"), F.Inventory->GetEquipment().FindBySlot(UPDInventoryComponent::BackpackSlot));

	}
	{
		FFixture F;
		F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
		for (int32 Index = 0; Index < 12; ++Index) F.Add(CargoId);
		TestEqual(TEXT("Moving a full worn bag into stash spills cargo"), F.Inventory->ServerExecuteStashCommand(
			F.FromEquipment(EPDInventoryCommandType::PutEquipmentIntoStash, UPDInventoryComponent::BackpackSlot)).Status, EPDInventoryCommandStatus::Applied);
		TestEqual(TEXT("Stash receives the bag"), F.Inventory->GetStash().CountByItemId(BagId), 1);
		TestEqual(TEXT("Stash path keeps eight cargo stacks"), F.Inventory->CountByItemId(CargoId), 8);
		TestEqual(TEXT("Stash path drops four cargo stacks"), WorldItems(F.World).Num(), 4);
	}
	{
		FFixture F;
		UPDItemDefinition* SmallBag = Definition(SmallBagId, EPDEquipmentType::Backpack);
		UPDItemContainerTrait* SmallContainer = NewObject<UPDItemContainerTrait>(SmallBag);
		SmallContainer->SlotCapacity = 2;
		SmallBag->Traits.Add(SmallContainer);
		F.Catalog = NewObject<UPDItemCatalog>();
		check(F.Catalog->Initialize({F.Helmet, F.Vest, F.Bag, SmallBag, Definition(CargoId, EPDEquipmentType::None)}, F.Error));
		F.Inventory->SetCatalogOverride(F.Catalog);
		F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
		for (int32 Index = 0; Index < 11; ++Index) F.Add(CargoId);
		const int32 SmallSlot = F.Add(SmallBagId);
		TestEqual(TEXT("Full larger bag swaps to smaller bag"), F.Equip(SmallSlot, UPDInventoryComponent::BackpackSlot).Status, EPDInventoryCommandStatus::Applied);
		TestEqual(TEXT("Smaller bag gives ten slots"), F.Inventory->GetSlotCapacity(), 10);
		TestEqual(TEXT("Old bag kept instead of cargo"), F.Inventory->CountByItemId(BagId), 1);
		TestEqual(TEXT("Nine cargo stacks remain after swap"), F.Inventory->CountByItemId(CargoId), 9);
		TestEqual(TEXT("Only two excess stacks dropped"), WorldItems(F.World).Num(), 2);
	}
	{
		FFixture F;
		F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
		for (int32 Index = 0; Index < 12; ++Index) F.Add(CargoId);
		const FPDInventoryDropHandler Drop = FPDInventoryDropHandler::CreateLambda([&F](const FPDItemInstance& Item)
		{
			return APDWorldItemActor::SpawnFromInstance(F.World, APDWorldItemActor::StaticClass(),
				F.Catalog->FindDefinition(Item.ItemId), Item, FTransform::Identity) != nullptr;
		});
		TestEqual(TEXT("Full bag drops successfully"), F.Inventory->ServerExecuteCommand(
			F.FromEquipment(EPDInventoryCommandType::DropEquipment, UPDInventoryComponent::BackpackSlot), Drop).Status, EPDInventoryCommandStatus::Applied);
		TestEqual(TEXT("Bag and four excess stacks on the ground"), WorldItems(F.World).Num(), 5);
		TestEqual(TEXT("Eight cargo stacks remain when bag itself is dropped"), F.Inventory->CountByItemId(CargoId), 8);
	}
	{
		FFixture F;
		F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
		for (int32 Index = 0; Index < 10; ++Index) F.Add(CargoId);
		F.Add(HelmetId);
		F.Add(HelmetId);
		const int32 Revision = F.Inventory->GetRevision();
		UPDItemDefinition* Cargo = const_cast<UPDItemDefinition*>(F.Catalog->FindDefinition(CargoId));
		// Invalidate a later spawn only after the first helmet actor has started spawning.
		const FDelegateHandle SpawnHandle = F.World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateLambda([Cargo](AActor* Actor)
		{
			if (Cast<APDWorldItemActor>(Actor)) Cargo->ItemId = FGameplayTag();
		}));
		int32 BagDrops = 0;
		const FPDInventoryDropHandler Drop = FPDInventoryDropHandler::CreateLambda([&BagDrops](const FPDItemInstance&) { ++BagDrops; return true; });
		const FPDInventoryCommandResult Result = F.Inventory->ServerExecuteCommand(
			F.FromEquipment(EPDInventoryCommandType::DropEquipment, UPDInventoryComponent::BackpackSlot), Drop);
		F.World->RemoveOnActorSpawnedHandler(SpawnHandle);
		Cargo->ItemId = CargoId;
		TestEqual(TEXT("Later overflow spawn failure rejects command"), Result.Status, EPDInventoryCommandStatus::DropFailed);
		TestEqual(TEXT("Partial batch actors are rolled back"), WorldItems(F.World).Num(), 0);
		TestEqual(TEXT("Bag spawn not attempted after overflow failure"), BagDrops, 0);
		TestEqual(TEXT("Partial batch failure preserves revision"), F.Inventory->GetRevision(), Revision);
		TestEqual(TEXT("Partial batch failure preserves inventory"), F.Inventory->GetContainer().GetUsedSlotCount(), 12);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentDeathTest, "PADO.Inventory.Equipment.CorpseTransfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentDeathTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FFixture F;
	F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
	F.Equip(F.Add(HelmetId), 2);
	for (int32 Index = 0; Index < 9; ++Index) F.Add(CargoId);
	AActor* Corpse = F.World->SpawnActor<AActor>();
	UPDLootContainerComponent* Loot = NewObject<UPDLootContainerComponent>(Corpse);
	Corpse->AddInstanceComponent(Loot);
	Loot->RegisterComponent();
	Loot->SetCatalogOverride(F.Catalog);
	TestEqual(TEXT("Worn equipment and added-section contents transferred together"), F.Inventory->ServerMoveAllIntoContainer(*Loot), 11);
	TestTrue(TEXT("Inventory emptied"), F.Inventory->GetContainer().IsEmpty());
	TestTrue(TEXT("Equipment emptied"), F.Inventory->GetEquipment().IsEmpty());
	TestEqual(TEXT("Backpack section deactivated"), F.Inventory->GetBackpackSlotCapacity(), 0);
	TestEqual(TEXT("Equipment effects removed"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetHeadArmorGradeAttribute()), 0.0f);
	TestEqual(TEXT("Loot preserves all instances"), Loot->GetContainer().GetUsedSlotCount(), 11);
	return true;
}

/** A vest adds storage exactly like the backpack. Each worn container affects only the items in its own slots. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDWornStorageTest, "PADO.Inventory.Equipment.WornStorageSections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDWornStorageTest::RunTest(const FString&)
{
	using namespace PDEquipmentTests;
	const auto WorldItems = [](UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<APDWorldItemActor> It(World); It; ++It) Count += IsValid(*It) && !It->IsActorBeingDestroyed() ? 1 : 0;
		return Count;
	};
	// Backpack 4 and vest 2 on top of base 8, all full: base 0-7, backpack 8-11, vest 12-13.
	const auto Setup = [](FFixture& F)
	{
		UPDItemContainerTrait* Pockets = NewObject<UPDItemContainerTrait>(F.Vest);
		Pockets->SlotCapacity = 2;
		Pockets->AdditionalMaxWeight = 5.0f;
		F.Vest->Traits.Add(Pockets);
		F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
		F.Equip(F.Add(VestId), UPDInventoryComponent::BodyArmorSlot);
		for (int32 Index = 0; Index < 14; ++Index) F.Add(CargoId);
	};
	const auto IdAt = [](const FFixture& F, int32 Slot)
	{
		const FPDItemInstance* Item = F.Inventory->GetContainer().FindBySlot(Slot);
		return Item ? Item->InstanceId : FGuid();
	};
	const auto SpawnDrop = [](FFixture& F)
	{
		return FPDInventoryDropHandler::CreateLambda([&F](const FPDItemInstance& Item)
		{
			return APDWorldItemActor::SpawnFromInstance(F.World, APDWorldItemActor::StaticClass(),
				F.Catalog->FindDefinition(Item.ItemId), Item, FTransform::Identity) != nullptr;
		});
	};
	{
		FFixture F;
		Setup(F);
		auto* Station = F.World->SpawnActor<APDStationGameState>(); F.World->SetGameState(Station);
		auto* Snapshot = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
		Snapshot->Phase = EPDStationPhase::StationOpen;
		Snapshot->Participants.AddDefaulted_GetRef().PlayerState = F.Body->GetPlayerState();
		UPDLootContainerComponent* Trash = Station->GetStationTrash(); Trash->SetCatalogOverride(F.Catalog);
		for (int32 Slot : {UPDInventoryComponent::BackpackSlot, UPDInventoryComponent::BodyArmorSlot})
		{
			const FPDInventoryCommandResult Result = F.Inventory->ServerExecuteContainerCommand(
				F.FromEquipment(EPDInventoryCommandType::PutEquipmentIntoContainer, Slot), *Trash);
			TestEqual(TEXT("Station trash receives the worn container and its contents"),
				Result.Status, EPDInventoryCommandStatus::Applied);
			TestNull(TEXT("Discarded equipment leaves its slot"), F.Inventory->GetEquipment().FindBySlot(Slot));
		}
		TestEqual(TEXT("Both worn containers enter trash"), Trash->GetContainer().CountByItemId(BagId) + Trash->GetContainer().CountByItemId(VestId), 2);
		TestEqual(TEXT("Only the eight pocket cargo stacks remain"), F.Inventory->CountByItemId(CargoId), 8);
		TestEqual(TEXT("Six cargo stacks enter trash with their containers"), Trash->GetContainer().CountByItemId(CargoId), 6);
		TestEqual(TEXT("Nothing spills to the ground"), WorldItems(F.World), 0);
	}
	{
		FFixture F;
		UPDItemDefinition* StoringVest = Definition(VestId, EPDEquipmentType::BodyArmor);
		StoringVest->Traits.Add(NewObject<UPDItemContainerTrait>(StoringVest));
		TestTrue(TEXT("Vest may add storage"), StoringVest->Validate(F.Error));
		UPDItemDefinition* StoringHelmet = Definition(HelmetId, EPDEquipmentType::Headwear);
		StoringHelmet->Traits.Add(NewObject<UPDItemContainerTrait>(StoringHelmet));
		TestFalse(TEXT("Helmet may not add storage"), StoringHelmet->Validate(F.Error));

		Setup(F);
		TestEqual(TEXT("Vest slots follow the backpack slots"), F.Inventory->GetSlotCapacity(), 14);
		TestEqual(TEXT("Vest section size"), F.Inventory->GetStorageSlotCapacity(UPDInventoryComponent::BodyArmorSlot), 2);
		TestEqual(TEXT("Backpack section size"), F.Inventory->GetBackpackSlotCapacity(), 4);
		TestEqual(TEXT("Weight bonuses add up"), F.Inventory->GetMaxWeight(), 35.0f);
		TestEqual(TEXT("Base slot has no owner"), F.Inventory->FindStorageEquipmentSlot(7), INDEX_NONE);
		TestEqual(TEXT("Slot 8 belongs to the backpack"), F.Inventory->FindStorageEquipmentSlot(8), UPDInventoryComponent::BackpackSlot);
		TestEqual(TEXT("Slot 12 belongs to the vest"), F.Inventory->FindStorageEquipmentSlot(12), UPDInventoryComponent::BodyArmorSlot);

		const FGuid FirstVestItem = IdAt(F, 12);
		const FGuid SecondVestItem = IdAt(F, 13);
		const FPDPersonalItemSnapshot Snapshot = F.Inventory->MakeSnapshot();
		ATPSCharacterBase* Other = PDCharacterTestUtils::SpawnPlayerCharacter(F.World, FVector(500, 0, 0));
		UPDInventoryComponent* Restored = UPDInventoryComponent::FindForPawn(Other);
		Restored->SetCatalogOverride(F.Catalog);
		TestTrue(TEXT("Snapshot with vest contents restores"), Restored->ServerApplySnapshot(Snapshot, F.Error));
		const FPDItemInstance* RestoredVestItem = Restored->GetContainer().FindBySlot(12);
		TestTrue(TEXT("Vest contents return to the vest slots"), RestoredVestItem && RestoredVestItem->InstanceId == FirstVestItem);
		TestEqual(TEXT("Restored vest section"), Restored->GetStorageSlotCapacity(UPDInventoryComponent::BodyArmorSlot), 2);

		TestEqual(TEXT("Full backpack unequips under the overflow rule"), F.Inventory->ServerExecuteCommand(
			F.FromEquipment(EPDInventoryCommandType::Unequip, UPDInventoryComponent::BackpackSlot)).Status, EPDInventoryCommandStatus::Applied);
		TestEqual(TEXT("Backpack contents and the last base item spill"), WorldItems(F.World), 5);
		const FPDItemInstance* LastBase = F.Inventory->GetContainer().FindBySlot(7);
		TestTrue(TEXT("Taken-off backpack keeps the last base slot"), LastBase && LastBase->ItemId == FGameplayTag(BagId));
		TestEqual(TEXT("Vest slots move up behind base storage"), IdAt(F, 8), FirstVestItem);
		TestEqual(TEXT("Vest items keep their order"), IdAt(F, 9), SecondVestItem);
		TestEqual(TEXT("Slot 8 now belongs to the vest"), F.Inventory->FindStorageEquipmentSlot(8), UPDInventoryComponent::BodyArmorSlot);
	}
	for (const int32 Dropped : UPDInventoryComponent::StorageEquipmentSlots)
	{
		// Dropping a worn container spills exactly its own slots; empty base slots stay empty and the
		// other worn container's items stay in their own slots.
		FFixture F;
		Setup(F);
		FPDItemInstance Removed;
		F.Inventory->ServerRemoveFromSlot(0, 1, Removed);
		F.Inventory->ServerRemoveFromSlot(1, 1, Removed);
		const bool bBackpack = Dropped == UPDInventoryComponent::BackpackSlot;
		const int32 DroppedCount = bBackpack ? 4 : 2;
		const FGuid KeptItem = IdAt(F, bBackpack ? 12 : 8);
		TestEqual(TEXT("Full worn container drops"), F.Inventory->ServerExecuteCommand(
			F.FromEquipment(EPDInventoryCommandType::DropEquipment, Dropped), SpawnDrop(F)).Status, EPDInventoryCommandStatus::Applied);
		TestEqual(TEXT("Container and each of its items on the ground"), WorldItems(F.World), DroppedCount + 1);
		TestNull(TEXT("Its items do not move into empty base slots"), F.Inventory->GetContainer().FindBySlot(0));
		TestNull(TEXT("Second empty base slot stays empty"), F.Inventory->GetContainer().FindBySlot(1));
		TestEqual(TEXT("The other container's item stays in its slots"), IdAt(F, 8), KeptItem);
		TestEqual(TEXT("Its section closes"), F.Inventory->GetSlotCapacity(), 14 - DroppedCount);
		TestEqual(TEXT("Only its items left the inventory"), F.Inventory->CountByItemId(CargoId), 12 - DroppedCount);
	}
	{
		// A full corpse keeps each worn container whose slots still hold leftovers.
		FFixture F;
		Setup(F);
		AActor* Corpse = F.World->SpawnActor<AActor>();
		UPDLootContainerComponent* Loot = NewObject<UPDLootContainerComponent>(Corpse);
		Corpse->AddInstanceComponent(Loot);
		Loot->RegisterComponent();
		Loot->SetCatalogOverride(F.Catalog);
		Loot->ServerCommitContainer(FPDItemContainer(3, FPDItemContainer::UnlimitedWeight));
		const FGuid VestItem = IdAt(F, 12);
		TestEqual(TEXT("Only one cargo moves once both worn containers are kept"), F.Inventory->ServerMoveAllIntoContainer(*Loot), 1);
		TestNotNull(TEXT("Backpack kept for its leftovers"), F.Inventory->GetEquipment().FindBySlot(UPDInventoryComponent::BackpackSlot));
		TestNotNull(TEXT("Vest kept for its leftovers"), F.Inventory->GetEquipment().FindBySlot(UPDInventoryComponent::BodyArmorSlot));
		TestEqual(TEXT("Vest leftovers keep their slot"), IdAt(F, 12), VestItem);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentGridTest, "PADO.UI.Inventory.EquipmentAndBackpackComposition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentGridTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FFixture F;
	F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
	for (int32 Index = 0; Index < 9; ++Index) F.Add(CargoId);
	APlayerController* PC = F.World->SpawnActor<APlayerController>();
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	LocalPlayer->PlayerController = PC;
	PC->Player = LocalPlayer;
	const TSubclassOf<UPDEquipmentPanelWidget> PanelClass = LoadClass<UPDEquipmentPanelWidget>(nullptr,
		TEXT("/Game/PADO/UI/Inventory/WBP_EquipmentPanel.WBP_EquipmentPanel_C"));
	if (!TestNotNull(TEXT("Actual equipment panel loads"), PanelClass.Get())) return false;
	UPDEquipmentPanelWidget* Panel = CreateWidget<UPDEquipmentPanelWidget>(PC, PanelClass);
	if (!TestNotNull(TEXT("Equipment panel initializes"), Panel)) return false;
	const TSharedRef<SWidget> PanelSlate = Panel->TakeWidget();
	const TCHAR* SlotNames[] = { TEXT("Slot_PrimaryWeapon"), TEXT("Slot_SecondaryWeapon"), TEXT("Slot_Headwear"),
		TEXT("Slot_UpperBody"), TEXT("Slot_Backpack") };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(SlotNames); ++Index)
	{
		UPDEquipmentSlotWidget* WearSlot = Cast<UPDEquipmentSlotWidget>(Panel->WidgetTree->FindWidget(SlotNames[Index]));
		if (TestNotNull(SlotNames[Index], WearSlot))
		{
			TestEqual(TEXT("Actual widget configured with its stable equipment index"), WearSlot->GetEquipmentSlot(), Index);
			TestTrue(TEXT("Equipment slot visible"), WearSlot->IsVisible());
		}
	}
	TestNull(TEXT("Unplanned lower-body slot removed from the actual widget tree"), Panel->WidgetTree->FindWidget(TEXT("Slot_LowerBody")));
	TestNull(TEXT("Unplanned footwear slot removed from the actual widget tree"), Panel->WidgetTree->FindWidget(TEXT("Slot_FootWear")));
	TestEqual(TEXT("Equipment storage has exactly five slots"), F.Inventory->GetEquipment().GetSlotCapacity(), 5);
	TestEqual(TEXT("Removed slot indices have no equipment category"), UPDInventoryComponent::GetEquipmentSlotType(5), EPDEquipmentType::None);
	const TSubclassOf<UPDInventorySlotGridWidget> GridClass = PDInventoryUI::GetPresentation(Panel).GridClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Configured grid class loads"), GridClass.Get())) return false;
	UPDInventorySlotGridWidget* BaseGrid = CreateWidget<UPDInventorySlotGridWidget>(PC, GridClass);
	UPDInventorySlotGridWidget* BackpackGrid = CreateWidget<UPDInventorySlotGridWidget>(PC, GridClass);
	BaseGrid->Refresh(*F.Inventory, 80.0f);
	BackpackGrid->Refresh(*F.Inventory, 80.0f, UPDInventoryComponent::BackpackSlot);
	auto CountTiles = [](UPDInventorySlotGridWidget* Grid)
	{
		int32 Count = 0;
		const UCanvasPanel* Canvas = CastChecked<UCanvasPanel>(Grid->WidgetTree->FindWidget(TEXT("Canvas_Items")));
		for (UWidget* Child : Canvas->GetAllChildren()) Count += Cast<UPDInventoryItemWidget>(Child) ? 1 : 0;
		return Count;
	};
	TestEqual(TEXT("Base section contains only its eight entries"), CountTiles(BaseGrid), 8);
	TestEqual(TEXT("Backpack section contains only the added-range entry"), CountTiles(BackpackGrid), 1);
	const UCanvasPanel* Canvas = CastChecked<UCanvasPanel>(BackpackGrid->WidgetTree->FindWidget(TEXT("Canvas_Items")));
	for (UWidget* Child : Canvas->GetAllChildren())
	{
		if (const UPDInventoryItemWidget* Tile = Cast<UPDInventoryItemWidget>(Child))
		{
			TestEqual(TEXT("Backpack tile retains the global RPC slot index"), Tile->GetSlotIndex(), 8);
			TestEqual(TEXT("Backpack tile begins at its own grid origin"), CastChecked<UCanvasPanelSlot>(Tile->Slot)->GetPosition(), FVector2D::ZeroVector);
		}
	}
	return true;
}

namespace PDEquipmentTests
{
	const TCHAR* VisualSkeletalMeshPath = TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube");
	const TCHAR* VisualStaticMeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");

	UPDItemEquipmentVisualTrait* AddVisual(UPDItemDefinition* Def, bool bSkeletal)
	{
		UPDItemEquipmentVisualTrait* Visual = NewObject<UPDItemEquipmentVisualTrait>(Def);
		if (bSkeletal)
		{
			Visual->SkeletalMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(VisualSkeletalMeshPath));
		}
		else
		{
			Visual->StaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(VisualStaticMeshPath));
			Visual->bUseLeaderPose = false;
			Visual->RelativeTransform = FTransform(FVector(0.0f, 0.0f, 20.0f));
		}
		Def->Traits.Add(Visual);
		return Visual;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentVisualTraitTest, "PADO.Inventory.Equipment.VisualTraitValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentVisualTraitTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FString Error;
	UPDItemDefinition* Helmet = Definition(HelmetId, EPDEquipmentType::Headwear);
	UPDItemEquipmentVisualTrait* Visual = AddVisual(Helmet, true);
	TestTrue(TEXT("Skeletal leader-pose visual on a wearable is valid"), Helmet->Validate(Error));
	Visual->StaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(VisualStaticMeshPath));
	TestFalse(TEXT("Both meshes rejected"), Visual->Validate(Error));
	Visual->SkeletalMesh.Reset();
	TestFalse(TEXT("Static mesh cannot use leader pose"), Visual->Validate(Error));
	Visual->bUseLeaderPose = false;
	TestTrue(TEXT("Socketed static mesh is valid"), Visual->Validate(Error));
	Visual->RelativeTransform.SetScale3D(FVector(1.0f, 0.0f, 1.0f));
	TestFalse(TEXT("Zero scale rejected"), Visual->Validate(Error));
	Visual->StaticMesh.Reset();
	TestFalse(TEXT("Missing mesh rejected"), Visual->Validate(Error));

	UPDItemDefinition* Vest = Definition(VestId, EPDEquipmentType::BodyArmor);
	UPDItemEquipmentVisualTrait* PerBody = AddVisual(Vest, true);
	const USkeletalMesh* BodyMesh = LoadObject<USkeletalMesh>(nullptr, VisualSkeletalMeshPath);
	if (!TestNotNull(TEXT("Engine skeletal mesh loads"), BodyMesh)) return false;
	const FSoftObjectPath FittedPath(TEXT("/Game/PADOTest/SKM_Vest_ForCube.SKM_Vest_ForCube"));
	PerBody->BodySkeletalMeshes.Add(TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(BodyMesh)), TSoftObjectPtr<USkeletalMesh>(FittedPath));
	TestTrue(TEXT("Per-body mesh is valid"), PerBody->Validate(Error));
	TestEqual(TEXT("A listed body wears its own fitted mesh"), PerBody->GetMeshPath(BodyMesh), FittedPath);
	TestEqual(TEXT("Other bodies wear the default mesh"), PerBody->GetMeshPath(nullptr), FSoftObjectPath(VisualSkeletalMeshPath));
	PerBody->BodySkeletalMeshes.Add(TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/PADOTest/SKM_OtherBody.SKM_OtherBody"))), TSoftObjectPtr<USkeletalMesh>());
	TestFalse(TEXT("Per-body entry without a mesh rejected"), PerBody->Validate(Error));

	UPDItemDefinition* Weapon = Definition(WeaponId, EPDEquipmentType::Weapon);
	AddVisual(Weapon, true);
	TestFalse(TEXT("Weapons are shown by the hand actor, not as worn visuals"), Weapon->Validate(Error));
	UPDItemDefinition* Cargo = Definition(CargoId, EPDEquipmentType::None);
	AddVisual(Cargo, true);
	TestFalse(TEXT("Non-equipment cannot be worn"), Cargo->Validate(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentVisualTest, "PADO.Inventory.Equipment.WornVisuals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentVisualTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	if (!TestNotNull(TEXT("Engine skeletal mesh loads"), LoadObject<USkeletalMesh>(nullptr, VisualSkeletalMeshPath)) ||
		!TestNotNull(TEXT("Engine static mesh loads"), LoadObject<UStaticMesh>(nullptr, VisualStaticMeshPath)))
	{
		return false;
	}
	FFixture F;
	AddVisual(F.Helmet, true);
	AddVisual(F.Vest, false);
	UPDEquipmentVisualComponent* Visuals = F.Body->GetEquipmentVisualComponent();
	if (!TestNotNull(TEXT("Every PADO body has an equipment visual component"), Visuals)) return false;
	Visuals->SetCatalogOverride(F.Catalog);
	USkeletalMeshComponent* BodyMesh = F.Body->GetMesh();

	TestEqual(TEXT("Helmet equipped"), F.Equip(F.Add(HelmetId), 2).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Vest equipped"), F.Equip(F.Add(VestId), 3).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Backpack equipped"), F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot).Status, EPDInventoryCommandStatus::Applied);
	const TArray<FPDWornEquipmentVisual> Worn = Visuals->GetWornItems();
	if (TestEqual(TEXT("All three wearables are listed"), Worn.Num(), 3))
	{
		TestEqual(TEXT("Listed in slot order"), Worn[0].Slot, 2);
		TestEqual(TEXT("Helmet listed by item id"), Worn[0].ItemId, FGameplayTag(HelmetId));
	}

	const USkeletalMeshComponent* HelmetMesh = Cast<USkeletalMeshComponent>(Visuals->GetVisualMesh(2));
	if (TestNotNull(TEXT("Helmet mesh created"), HelmetMesh))
	{
		TestTrue(TEXT("Helmet follows the body pose"), HelmetMesh->LeaderPoseComponent.Get() == BodyMesh);
		TestTrue(TEXT("Helmet attached to the body"), HelmetMesh->GetAttachParent() == BodyMesh);
		TestTrue(TEXT("Helmet never collides"), HelmetMesh->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
	}
	const UStaticMeshComponent* VestMesh = Cast<UStaticMeshComponent>(Visuals->GetVisualMesh(3));
	if (TestNotNull(TEXT("Static vest mesh created"), VestMesh))
	{
		TestEqual(TEXT("Static vest uses its offset"), VestMesh->GetRelativeLocation(), FVector(0.0f, 0.0f, 20.0f));
		TestTrue(TEXT("Static vest attached to the body"), VestMesh->GetAttachParent() == BodyMesh);
	}
	TestNull(TEXT("Wearable without a visual trait shows nothing"), Visuals->GetVisualMesh(UPDInventoryComponent::BackpackSlot));

	F.Add(CargoId);
	TestTrue(TEXT("Unrelated inventory changes keep the same mesh"), Visuals->GetVisualMesh(2) == HelmetMesh);

	TestEqual(TEXT("Helmet unequipped"), F.Inventory->ServerExecuteCommand(F.FromEquipment(EPDInventoryCommandType::Unequip, 2)).Status, EPDInventoryCommandStatus::Applied);
	TestNull(TEXT("Unequipped helmet mesh removed"), Visuals->GetVisualMesh(2));
	TestTrue(TEXT("Removed helmet mesh destroyed"), !IsValid(HelmetMesh) || HelmetMesh->IsBeingDestroyed());
	TestEqual(TEXT("Remaining wearables listed"), Visuals->GetWornItems().Num(), 2);

	// 같은 플레이어가 새 몸을 받으면 지금 입은 장비를 그대로 입는다.
	ATPSCharacterBase* NewBody = F.World->SpawnActor<ATPSCharacterBase>(FVector(500, 0, 0), FRotator::ZeroRotator);
	APDPlayerState* Player = Cast<APDPlayerState>(F.Inventory->GetOwner());
	F.Body->SetPlayerState(nullptr);
	NewBody->SetPlayerState(Player);
	NewBody->GetEquipmentVisualComponent()->SetCatalogOverride(F.Catalog);
	NewBody->InitializeAbilitySystem(Player->GetPDAbilitySystemComponent(), Player);
	TestEqual(TEXT("New body wears the current equipment"), NewBody->GetEquipmentVisualComponent()->GetWornItems().Num(), 2);
	TestNotNull(TEXT("New body creates the vest mesh"), NewBody->GetEquipmentVisualComponent()->GetVisualMesh(3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentCorpseVisualTest, "PADO.Inventory.Equipment.CorpseVisuals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentCorpseVisualTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	if (!TestNotNull(TEXT("Engine skeletal mesh loads"), LoadObject<USkeletalMesh>(nullptr, VisualSkeletalMeshPath)))
	{
		return false;
	}
	FFixture F;
	AddVisual(F.Helmet, true);
	AddVisual(F.Vest, true);
	UPDEquipmentVisualComponent* Visuals = F.Body->GetEquipmentVisualComponent();
	UPDCorpseLootComponent* Corpse = F.Body->GetCorpseLootComponent();
	Visuals->SetCatalogOverride(F.Catalog);
	Corpse->SetCatalogOverride(F.Catalog);
	F.Equip(F.Add(HelmetId), 2);
	F.Equip(F.Add(VestId), 3);

	F.Body->ReleaseBelongingsOnDeath();
	TestTrue(TEXT("Equipment moved into the corpse"), F.Inventory->GetEquipment().IsEmpty());
	TestTrue(TEXT("Visuals follow the corpse"), Visuals->IsFollowingCorpse());
	TestEqual(TEXT("Corpse still wears both items"), Visuals->GetWornItems().Num(), 2);
	TestNotNull(TEXT("Corpse helmet mesh kept"), Visuals->GetVisualMesh(2));

	// 죽은 뒤 인벤토리가 바뀌어도 시체 모습은 그대로다.
	FPDItemContainer NewEquipment(UPDInventoryComponent::EquipmentSlotCount, FPDItemContainer::UnlimitedWeight);
	Visuals->ServerShowEquipment(NewEquipment);
	TestEqual(TEXT("Later inventory changes do not undress the corpse"), Visuals->GetWornItems().Num(), 2);

	// 루팅으로 시체에서 모자를 꺼낸다.
	int32 HelmetSlot = INDEX_NONE;
	for (const FPDItemContainerEntry& Entry : Corpse->GetEntries())
	{
		if (Entry.Item.ItemId == FGameplayTag(HelmetId))
		{
			HelmetSlot = Entry.SlotIndex;
		}
	}
	if (!TestNotEqual(TEXT("Helmet is in the corpse"), HelmetSlot, int32(INDEX_NONE))) return false;
	FPDItemContainer Looted = Corpse->GetContainer();
	FPDItemInstance Removed;
	TestEqual(TEXT("Helmet taken out"), Looted.TryRemove(HelmetSlot, 1, Removed), EPDItemContainerResult::Success);
	Corpse->ServerCommitContainer(MoveTemp(Looted));
	const TArray<FPDWornEquipmentVisual> Remaining = Visuals->GetWornItems();
	if (TestEqual(TEXT("Looted helmet disappears from the corpse"), Remaining.Num(), 1))
	{
		TestEqual(TEXT("Vest stays on the corpse"), Remaining[0].ItemId, FGameplayTag(VestId));
	}
	TestNull(TEXT("Looted helmet mesh removed"), Visuals->GetVisualMesh(2));

	// 꺼낸 장비를 시체에 다시 넣어도 다시 입히지 않는다.
	TestEqual(TEXT("Helmet put back into the corpse"), Corpse->ServerAddItem(Removed), EPDItemContainerResult::Success);
	TestEqual(TEXT("Put-in items are not worn by the corpse"), Visuals->GetWornItems().Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentVisualHidesBodyTest, "PADO.Inventory.Equipment.WornVisualsHideBodyParts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentVisualHidesBodyTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	if (!TestNotNull(TEXT("Engine skeletal mesh loads"), LoadObject<USkeletalMesh>(nullptr, VisualSkeletalMeshPath)))
	{
		return false;
	}
	const TCHAR* NotAMeshPath = TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial");
	if (!TestNotNull(TEXT("Engine material loads"), LoadObject<UObject>(nullptr, NotAMeshPath)))
	{
		return false;
	}
	const FName HairName(TEXT("Hair"));
	const auto AddBodyPart = [](AActor* Body, const TCHAR* Name)
	{
		USceneComponent* Part = NewObject<USceneComponent>(Body, Name);
		Part->RegisterComponent();
		return Part;
	};

	{
		FFixture F;
		AddVisual(F.Helmet, true)->HiddenBodyComponents.Add(HairName);
		AddVisual(F.Vest, true);
		F.Body->GetEquipmentVisualComponent()->SetCatalogOverride(F.Catalog);
		USceneComponent* Hair = AddBodyPart(F.Body, TEXT("Hair"));
		USceneComponent* Eyebrows = AddBodyPart(F.Body, TEXT("Eyebrows"));

		F.Equip(F.Add(VestId), 3);
		TestTrue(TEXT("A wearable that lists nothing hides nothing"), Hair->GetVisibleFlag());

		F.Equip(F.Add(HelmetId), 2);
		TestFalse(TEXT("Helmet hides the part it lists"), Hair->GetVisibleFlag());
		TestTrue(TEXT("Helmet keeps parts it does not list"), Eyebrows->GetVisibleFlag());
		F.Add(CargoId);
		TestFalse(TEXT("Unrelated inventory changes keep it hidden"), Hair->GetVisibleFlag());

		F.Inventory->ServerExecuteCommand(F.FromEquipment(EPDInventoryCommandType::Unequip, 2));
		TestTrue(TEXT("Taking the helmet off shows the part again"), Hair->GetVisibleFlag());

		// 다른 이유로 꺼져 있던 컴포넌트는 벗어도 켜지 않는다.
		Hair->SetVisibility(false);
		F.Equip(F.Add(HelmetId), 2);
		F.Inventory->ServerExecuteCommand(F.FromEquipment(EPDInventoryCommandType::Unequip, 2));
		TestFalse(TEXT("A part hidden for another reason stays hidden"), Hair->GetVisibleFlag());
	}
	{
		// 두 장비가 같은 곳을 가리면 하나를 벗어도 꺼진 채다.
		FFixture F;
		AddVisual(F.Helmet, true)->HiddenBodyComponents.Add(HairName);
		AddVisual(F.Vest, true)->HiddenBodyComponents.Add(HairName);
		F.Body->GetEquipmentVisualComponent()->SetCatalogOverride(F.Catalog);
		USceneComponent* Hair = AddBodyPart(F.Body, TEXT("Hair"));
		F.Equip(F.Add(HelmetId), 2);
		F.Equip(F.Add(VestId), 3);
		F.Inventory->ServerExecuteCommand(F.FromEquipment(EPDInventoryCommandType::Unequip, 2));
		TestFalse(TEXT("The other wearable still hides the part"), Hair->GetVisibleFlag());
		F.Inventory->ServerExecuteCommand(F.FromEquipment(EPDInventoryCommandType::Unequip, 3));
		TestTrue(TEXT("Taking both off shows the part again"), Hair->GetVisibleFlag());
	}
	{
		// 메시가 없으면(불러오는 중이거나 실패) 가리지 않는다.
		FFixture F;
		UPDItemEquipmentVisualTrait* NoMesh = AddVisual(F.Helmet, true);
		NoMesh->HiddenBodyComponents.Add(HairName);
		NoMesh->SkeletalMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(NotAMeshPath));
		UPDEquipmentVisualComponent* Visuals = F.Body->GetEquipmentVisualComponent();
		Visuals->SetCatalogOverride(F.Catalog);
		USceneComponent* Hair = AddBodyPart(F.Body, TEXT("Hair"));
		AddExpectedMessagePlain(TEXT("불러오지 못했습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		F.Equip(F.Add(HelmetId), 2);
		TestNull(TEXT("No mesh was attached"), Visuals->GetVisualMesh(2));
		TestTrue(TEXT("Without a mesh the part stays visible"), Hair->GetVisibleFlag());
	}
	{
		// 같은 플레이어가 새 몸을 받으면 새 몸도 처음부터 가린다.
		FFixture F;
		AddVisual(F.Helmet, true)->HiddenBodyComponents.Add(HairName);
		F.Body->GetEquipmentVisualComponent()->SetCatalogOverride(F.Catalog);
		F.Equip(F.Add(HelmetId), 2);
		ATPSCharacterBase* NewBody = F.World->SpawnActor<ATPSCharacterBase>(FVector(500, 0, 0), FRotator::ZeroRotator);
		USceneComponent* NewHair = AddBodyPart(NewBody, TEXT("Hair"));
		APDPlayerState* Player = Cast<APDPlayerState>(F.Inventory->GetOwner());
		F.Body->SetPlayerState(nullptr);
		NewBody->SetPlayerState(Player);
		NewBody->GetEquipmentVisualComponent()->SetCatalogOverride(F.Catalog);
		NewBody->InitializeAbilitySystem(Player->GetPDAbilitySystemComponent(), Player);
		TestNotNull(TEXT("New body wears the helmet"), NewBody->GetEquipmentVisualComponent()->GetVisualMesh(2));
		TestFalse(TEXT("New body hides the part"), NewHair->GetVisibleFlag());
	}
	{
		// 시체는 헬멧이 남아 있는 동안 가리고, 루팅으로 꺼내면 되돌린다.
		FFixture F;
		AddVisual(F.Helmet, true)->HiddenBodyComponents.Add(HairName);
		UPDCorpseLootComponent* Corpse = F.Body->GetCorpseLootComponent();
		F.Body->GetEquipmentVisualComponent()->SetCatalogOverride(F.Catalog);
		Corpse->SetCatalogOverride(F.Catalog);
		USceneComponent* Hair = AddBodyPart(F.Body, TEXT("Hair"));
		F.Equip(F.Add(HelmetId), 2);
		F.Body->ReleaseBelongingsOnDeath();
		TestFalse(TEXT("Corpse wearing the helmet keeps the part hidden"), Hair->GetVisibleFlag());

		int32 HelmetSlot = INDEX_NONE;
		for (const FPDItemContainerEntry& Entry : Corpse->GetEntries())
		{
			if (Entry.Item.ItemId == FGameplayTag(HelmetId))
			{
				HelmetSlot = Entry.SlotIndex;
			}
		}
		if (!TestNotEqual(TEXT("Helmet is in the corpse"), HelmetSlot, int32(INDEX_NONE))) return false;
		FPDItemContainer Looted = Corpse->GetContainer();
		FPDItemInstance Removed;
		Looted.TryRemove(HelmetSlot, 1, Removed);
		Corpse->ServerCommitContainer(MoveTemp(Looted));
		TestTrue(TEXT("Looting the helmet shows the part again"), Hair->GetVisibleFlag());
	}
	return true;
}
#endif
