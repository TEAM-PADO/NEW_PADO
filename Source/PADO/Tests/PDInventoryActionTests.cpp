// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "Inventory/Loot/PDCorpseLootComponent.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/Struct/PDInventoryServiceTransaction.h"
#include "Character/PDPlayerController.h"
#include "Item/Component/PDWeaponMagazineComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/PDWorldItemActor.h"
#include "Item/Trait/PDItemAmmoTrait.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "UI/Inventory/PDInventoryUICommands.h"
#include "UObject/UnrealType.h"

namespace PDInventoryActionTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(WeaponId, "Item.Id.Weapon.InventoryActionTest");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AmmoId, "Item.Id.Ammo.InventoryActionTest");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(CargoId, "Test.InventoryAction.Cargo");

	FPDItemContainerEntry Entry(int32 Slot, const FPDItemInstance& Item)
	{
		FPDItemContainerEntry Value;
		Value.SlotIndex = Slot;
		Value.Item = Item;
		return Value;
	}

	FPDItemInstance Weapon(int32 Rounds = 7)
	{
		auto Value = FPDItemInstance::MakeNew(WeaponId, 1);
		Value.LoadedAmmo = Rounds;
		Value.LoadedAmmoItemId = Rounds ? FGameplayTag(AmmoId) : FGameplayTag();
		return Value;
	}

	struct FFixture
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
		UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Body);
		APDPlayerState* Viewer = Body->GetPlayerState<APDPlayerState>();
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
		FString Error;

		FFixture()
		{
			auto* Gun = NewObject<UPDItemDefinition>(Catalog);
			Gun->ItemId = WeaponId;
			Gun->Weight = 1.f;
			Gun->Presentation.StaticMesh = NewObject<UStaticMesh>(Gun);
			Gun->Presentation.bSimulatePhysicsInWorld = false;
			auto* Magazine = NewObject<UPDItemMagazineTrait>(Gun);
			Magazine->Capacity = 30;
			Magazine->Caliber = AmmoId;
			Magazine->StartingAmmoItemId = AmmoId;
			Gun->Traits.Add(Magazine);
			auto* Ammo = NewObject<UPDItemDefinition>(Catalog);
			Ammo->ItemId = AmmoId;
			Ammo->MaxStackSize = 60;
			Ammo->Weight = .01f;
			auto* AmmoTrait = NewObject<UPDItemAmmoTrait>(Ammo);
			AmmoTrait->Caliber = AmmoId;
			Ammo->Traits.Add(AmmoTrait);
			auto* Cargo = NewObject<UPDItemDefinition>(Catalog);
			Cargo->ItemId = CargoId;
			Cargo->Weight = .1f;
			check(Catalog->Initialize({Gun, Ammo, Cargo}, Error));
			Inventory->SetCatalogOverride(Catalog);
		}
		~FFixture() { PDTestWorldUtils::DestroyTestWorld(World); }

		FPDInventoryReplicatedState& State()
		{
			return *FindFProperty<FStructProperty>(Inventory->GetClass(), TEXT("State"))
				->ContainerPtrToValuePtr<FPDInventoryReplicatedState>(Inventory);
		}
		UPDLootContainerComponent* MakeLoot(bool bCorpse, int32 Slots = 8)
		{
			auto* Owner = World->SpawnActor<AActor>();
			UPDLootContainerComponent* Loot = bCorpse ? NewObject<UPDCorpseLootComponent>(Owner) : NewObject<UPDLootContainerComponent>(Owner);
			Owner->AddInstanceComponent(Loot);
			Loot->RegisterComponent();
			Loot->SetCatalogOverride(Catalog);
			Loot->ServerCommitContainer(FPDItemContainer(Slots, FPDItemContainer::UnlimitedWeight));
			return Loot;
		}
		void Reveal(UPDLootContainerComponent& Loot, FGameplayTag Id)
		{
			Loot.ServerBeginViewing(Viewer);
			Loot.ServerRevealItemKindFor(Viewer, Id);
		}
		FPDInventoryCommandResult Execute(const FPDInventoryCommand& Command, UPDLootContainerComponent* Loot = nullptr)
		{
			if (Command.Type == EPDInventoryCommandType::TransferSafePocket) return Inventory->ServerExecuteSafePocketCommand(Command, Loot);
			return Loot ? Inventory->ServerExecuteContainerCommand(Command, *Loot)
				: UPDInventoryComponent::IsStashCommand(Command.Type) ? Inventory->ServerExecuteStashCommand(Command)
				: Inventory->ServerExecuteCommand(Command);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryActionsUnloadTest, "PADO.Inventory.Actions.UnloadAllLocations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryActionsUnloadTest::RunTest(const FString&)
{
	using namespace PDInventoryActionTests;
	// Separate corpse and box instances exercise both real component types.
	for (int32 Surface = 0; Surface < 5; ++Surface)
	{
		FFixture F;
		const auto Loaded = Weapon();
		FPDPersonalItemSnapshot Seed;
		if (Surface == 0) Seed.Inventory.Add(Entry(0, Loaded));
		if (Surface == 1) Seed.Equipment.Add(Entry(0, Loaded));
		if (Surface == 2) Seed.Stash.Add(Entry(83, Loaded));
		if (!TestTrue(TEXT("Unload snapshot restored"), F.Inventory->ServerApplySnapshot(Seed, F.Error))) return false;
		auto* Loot = Surface >= 3 ? F.MakeLoot(Surface == 3) : nullptr;
		if (Loot) { Loot->ServerAddItem(Loaded); F.Reveal(*Loot, WeaponId); }
		const auto Type = Surface == 0 ? EPDInventoryCommandType::UnloadAmmo
			: Surface == 1 ? EPDInventoryCommandType::UnloadAmmoFromEquipment
			: Surface == 2 ? EPDInventoryCommandType::UnloadAmmoInStash : EPDInventoryCommandType::UnloadAmmoInContainer;
		auto Command = PDInventoryUICommands::MakeCommand(Type, Loaded, Surface == 2 ? 83 : 0);
		Command.ExpectedContainer = Loot;
		const FString Label = FString::Printf(TEXT("Surface %d"), Surface);
		TestEqual(Label + TEXT(" unload applied"), F.Execute(Command, Loot).Status, EPDInventoryCommandStatus::Applied);
		const auto& Source = Loot ? Loot->GetContainer() : Surface == 1 ? F.Inventory->GetEquipment()
			: Surface == 2 ? F.Inventory->GetStash() : F.Inventory->GetContainer();
		const auto* Stored = Source.FindByInstanceId(Loaded.InstanceId);
		if (!TestNotNull(Label + TEXT(" weapon remains in source"), Stored)) return false;
		TestEqual(Label + TEXT(" magazine emptied"), Stored->LoadedAmmo, 0);
		TestFalse(Label + TEXT(" loaded kind cleared"), Stored->LoadedAmmoItemId.IsValid());
		const auto& Destination = Surface == 1 ? F.Inventory->GetContainer() : Source;
		TestEqual(Label + TEXT(" rounds returned to the correct destination"), Destination.CountByItemId(AmmoId), 7);
		const int32 Revision = F.Inventory->GetRevision();
		TestEqual(Label + TEXT(" replay rejected"), F.Execute(Command, Loot).Status, EPDInventoryCommandStatus::Rejected);
		TestEqual(Label + TEXT(" replay does not commit"), F.Inventory->GetRevision(), Revision);
		TestEqual(Label + TEXT(" replay cannot duplicate rounds"), Destination.CountByItemId(AmmoId), 7);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryActionsCapacityTest, "PADO.Inventory.Actions.UnloadCapacityAndHeldMagazine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryActionsCapacityTest::RunTest(const FString&)
{
	using namespace PDInventoryActionTests;
	for (int32 Surface = 0; Surface < 5; ++Surface)
	{
		FFixture F;
		const auto Loaded = Weapon();
		auto* Loot = Surface >= 3 ? F.MakeLoot(Surface == 3, 1) : nullptr;
		FPDItemContainer* Source = Loot ? nullptr : Surface == 1 ? &F.State().Equipment : Surface == 2 ? &F.State().Stash : &F.State().Container;
		if (Loot) { Loot->ServerAddItem(Loaded); F.Reveal(*Loot, WeaponId); }
		else
		{
			if (Surface != 1) *Source = FPDItemContainer(1, FPDItemContainer::UnlimitedWeight);
			check(Source->TryAddAll(Loaded, *F.Catalog) == EPDItemContainerResult::Success);
		}
		if (Surface == 1)
		{
			F.State().Container = FPDItemContainer(1, 20.f);
			F.State().Container.TryAddAll(FPDItemInstance::MakeNew(AmmoId, 60), *F.Catalog);
		}
		const auto Type = Surface == 0 ? EPDInventoryCommandType::UnloadAmmo : Surface == 1 ? EPDInventoryCommandType::UnloadAmmoFromEquipment
			: Surface == 2 ? EPDInventoryCommandType::UnloadAmmoInStash : EPDInventoryCommandType::UnloadAmmoInContainer;
		auto Command = PDInventoryUICommands::MakeCommand(Type, Loaded, 0);
		Command.ExpectedContainer = Loot;
		const int32 Revision = F.Inventory->GetRevision();
		TestEqual(TEXT("Full destination rejects entire unload"), F.Execute(Command, Loot).Status, EPDInventoryCommandStatus::Rejected);
		TestEqual(TEXT("Rejected unload preserves revision"), F.Inventory->GetRevision(), Revision);
		TestEqual(TEXT("Rejected unload preserves loaded rounds"), (Loot ? Loot->GetContainer() : *Source).FindBySlot(0)->LoadedAmmo, 7);
	}
	{
		FFixture F;
		const auto Loaded = Weapon();
		F.State().Container = FPDItemContainer(3, 1.07f);
		check(F.State().Container.TryAddAll(Loaded, *F.Catalog) == EPDItemContainerResult::Success);
		TestEqual(TEXT("Unloading at the exact weight limit does not count rounds twice"),
			F.Execute(PDInventoryUICommands::MakeCommand(EPDInventoryCommandType::UnloadAmmo, Loaded, 0)).Status, EPDInventoryCommandStatus::Applied);
	}
	{
		FFixture F;
		if (!TestTrue(TEXT("Held fixture has a hand socket"), PDCharacterTestUtils::ConfigureHolderSocket(F.Body))) return false;
		const auto Loaded = Weapon();
		F.Inventory->ServerAddItem(Loaded);
		auto Equip = PDInventoryUICommands::MakeCommand(EPDInventoryCommandType::Equip, Loaded, 0);
		Equip.TargetSlot = 0;
		TestEqual(TEXT("Weapon equipped and held"), F.Execute(Equip).Status, EPDInventoryCommandStatus::Applied);
		auto* Held = F.Body->GetHeldItemComponent()->GetHeldItem();
		if (!TestNotNull(TEXT("Real held weapon actor"), Held)) return false;
		auto* Magazine = Held->GetMagazineComponent();
		if (!TestNotNull(TEXT("Real magazine component"), Magazine)) return false;
		Magazine->InitializeMagazineWithAmmo(5, AmmoId);
		for (int32 Index = 0; Index < 8; ++Index) F.Inventory->ServerCreateItem(CargoId, 1);
		const auto Unload = PDInventoryUICommands::MakeCommand(EPDInventoryCommandType::UnloadAmmoFromEquipment, Loaded, 0);
		TestEqual(TEXT("Full bag preserves held magazine"), F.Execute(Unload).Status, EPDInventoryCommandStatus::Rejected);
		TestEqual(TEXT("Held rounds survive rejection"), Magazine->GetCurrentMagazineAmmo(), 5);
		FPDItemInstance Removed;
		F.Inventory->ServerRemoveFromSlot(0, 1, Removed);
		const int32 Revision = F.Inventory->GetRevision();
		TestEqual(TEXT("Held unload applied once space exists"), F.Execute(Unload).Status, EPDInventoryCommandStatus::Applied);
		TestEqual(TEXT("Only current live rounds returned"), F.Inventory->CountByItemId(AmmoId), 5);
		TestEqual(TEXT("Live magazine cleared"), Magazine->GetCurrentMagazineAmmo(), 0);
		TestEqual(TEXT("Stored magazine cleared"), F.Inventory->GetEquipment().FindBySlot(0)->LoadedAmmo, 0);
		TestEqual(TEXT("Held magazine callback does not commit twice"), F.Inventory->GetRevision(), Revision + 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryActionsSplitTest, "PADO.Inventory.Actions.SplitAllContainers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryActionsSplitTest::RunTest(const FString&)
{
	using namespace PDInventoryActionTests;
	for (int32 Surface = 0; Surface < 4; ++Surface)
	{
		FFixture F;
		const auto Stack = FPDItemInstance::MakeNew(AmmoId, 10);
		auto* Loot = Surface >= 2 ? F.MakeLoot(Surface == 2) : nullptr;
		if (Loot) { Loot->ServerAddItem(Stack); F.Reveal(*Loot, AmmoId); }
		else (Surface == 0 ? F.State().Container : F.State().Stash).TryAddAll(Stack, *F.Catalog);
		auto Command = PDInventoryUICommands::MakeCommand(Surface == 0 ? EPDInventoryCommandType::Split
			: Surface == 1 ? EPDInventoryCommandType::SplitInStash : EPDInventoryCommandType::SplitInContainer, Stack, 0);
		Command.Quantity = 3;
		Command.ExpectedContainer = Loot;
		TestEqual(TEXT("Split applied at each source"), F.Execute(Command, Loot).Status, EPDInventoryCommandStatus::Applied);
		const auto& Container = Loot ? Loot->GetContainer() : Surface == 0 ? F.Inventory->GetContainer() : F.Inventory->GetStash();
		TestEqual(TEXT("Source keeps remaining amount"), Container.FindBySlot(0)->Quantity, 7);
		TestEqual(TEXT("New stack gets chosen amount"), Container.FindBySlot(1)->Quantity, 3);
		TestTrue(TEXT("New stack has a distinct identity"), Container.FindBySlot(1)->InstanceId != Stack.InstanceId);
		TestEqual(TEXT("Split conserves quantity"), Container.CountByItemId(AmmoId), 10);
		if (Loot) TestTrue(TEXT("Split output stays revealed"), Loot->IsRevealedFor(F.Viewer, Container.FindBySlot(1)->InstanceId));
		TestEqual(TEXT("Delayed split cannot repeat against changed quantity"), F.Execute(Command, Loot).Status, EPDInventoryCommandStatus::Stale);
	}
	for (int32 Surface = 0; Surface < 4; ++Surface)
	{
		FFixture F;
		const auto Stack = FPDItemInstance::MakeNew(AmmoId, 10);
		auto* Loot = Surface >= 2 ? F.MakeLoot(Surface == 2, 1) : nullptr;
		if (Loot) { Loot->ServerAddItem(Stack); F.Reveal(*Loot, AmmoId); }
		else
		{
			auto& Container = Surface == 0 ? F.State().Container : F.State().Stash;
			Container = FPDItemContainer(1, FPDItemContainer::UnlimitedWeight);
			Container.TryAddAll(Stack, *F.Catalog);
		}
		auto Command = PDInventoryUICommands::MakeCommand(Surface == 0 ? EPDInventoryCommandType::Split
			: Surface == 1 ? EPDInventoryCommandType::SplitInStash : EPDInventoryCommandType::SplitInContainer, Stack, 0);
		Command.Quantity = 3;
		Command.ExpectedContainer = Loot;
		const int32 Revision = F.Inventory->GetRevision();
		TestEqual(TEXT("A full source rejects splitting"), F.Execute(Command, Loot).Status, EPDInventoryCommandStatus::Rejected);
		const auto& Container = Loot ? Loot->GetContainer() : Surface == 0 ? F.Inventory->GetContainer() : F.Inventory->GetStash();
		TestEqual(TEXT("Rejected split preserves source amount"), Container.FindBySlot(0)->Quantity, 10);
		TestEqual(TEXT("Rejected split creates no extra stack"), Container.GetUsedSlotCount(), 1);
		TestEqual(TEXT("Rejected split does not commit"), F.Inventory->GetRevision(), Revision);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryActionsEquipTest, "PADO.Inventory.Actions.EquipAllSources",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryActionsEquipTest::RunTest(const FString&)
{
	using namespace PDInventoryActionTests;
	for (int32 Surface = 0; Surface < 4; ++Surface)
	{
		for (const bool bFullBag : {false, true})
		{
			FFixture F;
			const auto Old = Weapon(9), Incoming = Weapon(4);
			FPDPersonalItemSnapshot Seed;
			Seed.Equipment = {Entry(0, Old), Entry(1, Weapon(6))};
			if (Surface == 0) Seed.Inventory.Add(Entry(0, Incoming));
			if (Surface == 1) Seed.Stash.Add(Entry(83, Incoming));
			if (bFullBag) for (int32 Slot = Surface == 0 ? 1 : 0; Slot < 8; ++Slot)
				Seed.Inventory.Add(Entry(Slot, FPDItemInstance::MakeNew(CargoId, 1)));
			if (!TestTrue(TEXT("Replacement snapshot restored"), F.Inventory->ServerApplySnapshot(Seed, F.Error))) return false;
			auto* Loot = Surface >= 2 ? F.MakeLoot(Surface == 2) : nullptr;
			if (Loot) { Loot->ServerAddItem(Incoming); F.Reveal(*Loot, WeaponId); }
			auto Command = PDInventoryUICommands::MakeCommand(Surface == 0 ? EPDInventoryCommandType::Equip
				: Surface == 1 ? EPDInventoryCommandType::TakeFromStashToEquipment : EPDInventoryCommandType::TakeFromContainerToEquipment,
				Incoming, Surface == 1 ? 83 : 0);
			Command.TargetSlot = 0;
			Command.bAllowEquipmentSwap = true;
			Command.ExpectedContainer = Loot;
			Command.ExpectedTargetId = FGuid::NewGuid();
			TestEqual(TEXT("Changed target is rejected at every source"), F.Execute(Command, Loot).Status, EPDInventoryCommandStatus::Stale);
			Command.ExpectedTargetId = Old.InstanceId;
			const bool bShouldApply = !bFullBag || Surface == 0;
			const int32 Revision = F.Inventory->GetRevision();
			TestEqual(TEXT("Replacement follows the same final bag capacity rule"), F.Execute(Command, Loot).Status,
				bShouldApply ? EPDInventoryCommandStatus::Applied : EPDInventoryCommandStatus::Rejected);
			TestEqual(TEXT("Equipment identity follows transaction result"), F.Inventory->GetEquipment().FindBySlot(0)->InstanceId,
				bShouldApply ? Incoming.InstanceId : Old.InstanceId);
			if (bShouldApply)
			{
				const auto* Returned = F.Inventory->GetContainer().FindByInstanceId(Old.InstanceId);
				if (!TestNotNull(TEXT("Replaced equipment returns to bag"), Returned)) return false;
				TestEqual(TEXT("Returned equipment preserves its rounds"), Returned->LoadedAmmo, 9);
				const auto& Source = Loot ? Loot->GetContainer() : Surface == 1 ? F.Inventory->GetStash() : F.Inventory->GetContainer();
				TestNull(TEXT("Incoming equipment leaves its original container"), Source.FindByInstanceId(Incoming.InstanceId));
			}
			else
			{
				TestEqual(TEXT("Failed replacement does not commit"), F.Inventory->GetRevision(), Revision);
				const auto& Source = Loot ? Loot->GetContainer() : F.Inventory->GetStash();
				TestNotNull(TEXT("Failed replacement preserves incoming item"), Source.FindByInstanceId(Incoming.InstanceId));
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryActionsLootGuardTest, "PADO.Inventory.Actions.LootGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryActionsLootGuardTest::RunTest(const FString&)
{
	using namespace PDInventoryActionTests;
	FFixture F;
	auto* Loot = F.MakeLoot(false);
	auto* Other = F.MakeLoot(true);
	const auto Loaded = Weapon();
	Loot->ServerAddItem(Loaded);
	auto Unload = PDInventoryUICommands::MakeCommand(EPDInventoryCommandType::UnloadAmmoInContainer, Loaded, 0);
	Unload.ExpectedContainer = Loot;
	TestEqual(TEXT("Unknown weapon cannot be unloaded"), F.Execute(Unload, Loot).Status, EPDInventoryCommandStatus::NotAllowed);
	F.Reveal(*Loot, WeaponId);
	TestEqual(TEXT("Delayed request cannot act on another opened container"), F.Execute(Unload, Other).Status, EPDInventoryCommandStatus::Stale);
	Unload.ExpectedSourceId = FGuid::NewGuid();
	TestEqual(TEXT("Replaced source cannot be unloaded"), F.Execute(Unload, Loot).Status, EPDInventoryCommandStatus::Stale);
	TestEqual(TEXT("Rejected requests preserve loaded rounds"), Loot->GetContainer().FindBySlot(0)->LoadedAmmo, 7);
	TestEqual(TEXT("Rejected requests create no ammunition"), Loot->GetContainer().CountByItemId(AmmoId), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryActionsAccessTest, "PADO.Inventory.Actions.CommandAccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryActionsAccessTest::RunTest(const FString&)
{
	using namespace PDInventoryActionTests;
	FFixture F;
	auto* Controller = F.World->SpawnActor<APDPlayerController>();
	Controller->PlayerState = F.Viewer;
	Controller->Possess(F.Body);
	auto* Commands = Controller->GetInventoryCommandComponent();
	auto* Box = F.World->SpawnActor<APDLootBoxActor>(FVector(100.f, 0.f, 0.f), FRotator::ZeroRotator);
	auto* Loot = Box->GetLootContainer();
	Loot->SetCatalogOverride(F.Catalog);
	const auto Loaded = Weapon();
	Loot->ServerAddItem(Loaded);
	auto Unload = PDInventoryUICommands::MakeCommand(EPDInventoryCommandType::UnloadAmmoInContainer, Loaded, 0);
	Unload.ExpectedContainer = Loot;
	Commands->SubmitCommand(Unload);
	TestEqual(TEXT("Closed container cannot be unloaded through the real endpoint"), Loot->GetContainer().FindBySlot(0)->LoadedAmmo, 7);
	if (!TestTrue(TEXT("Nearby real box can be opened"), Commands->ServerOpenContainer(Loot))) return false;
	F.Reveal(*Loot, WeaponId);
	Commands->SubmitCommand(Unload);
	TestEqual(TEXT("Opened box unload uses the real endpoint"), Loot->GetContainer().FindBySlot(0)->LoadedAmmo, 0);
	TestEqual(TEXT("Opened box receives its rounds"), Loot->GetContainer().CountByItemId(AmmoId), 7);
	const auto Ammo = *Loot->GetContainer().FindBySlot(1);
	auto Split = PDInventoryUICommands::MakeCommand(EPDInventoryCommandType::SplitInContainer, Ammo, 1);
	Split.Quantity = 3;
	Split.ExpectedContainer = Loot;
	Commands->CloseContainer();
	Commands->SubmitCommand(Split);
	TestEqual(TEXT("Closed container cannot be split"), Loot->GetContainer().FindBySlot(1)->Quantity, 7);
	if (!TestTrue(TEXT("Box reopens"), Commands->ServerOpenContainer(Loot))) return false;
	Box->SetActorLocation(FVector(10000.f, 0.f, 0.f));
	Commands->SubmitCommand(Split);
	TestEqual(TEXT("Out-of-reach split preserves quantity"), Loot->GetContainer().FindBySlot(1)->Quantity, 7);
	Box->SetActorLocation(FVector(100.f, 0.f, 0.f));
	Commands->SubmitCommand(Split);
	TestEqual(TEXT("Reachable split executes through the real endpoint"), Loot->GetContainer().FindBySlot(1)->Quantity, 4);
	TestEqual(TEXT("Endpoint split conserves ammunition"), Loot->GetContainer().CountByItemId(AmmoId), 7);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryBulkStoreTest, "PADO.Inventory.Actions.BulkStore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryBulkStoreTest::RunTest(const FString&)
{
	using namespace PDInventoryActionTests;
	FFixture F;
	const auto Gear = Weapon(0);
	const auto Pocket = FPDItemInstance::MakeNew(CargoId, 1);
	const auto Cargo = FPDItemInstance::MakeNew(CargoId, 1);
	const auto Ammo = FPDItemInstance::MakeNew(AmmoId, 5);
	FPDPersonalItemSnapshot Seed;
	Seed.Inventory = {Entry(0, Cargo), Entry(1, Ammo)};
	Seed.Equipment = {Entry(0, Gear)}; Seed.SafePocket = {Entry(0, Pocket)};
	TestTrue(TEXT("Bulk fixture restored"), F.Inventory->ServerApplySnapshot(Seed, F.Error));
	F.State().Stash = FPDItemContainer(1, FPDItemContainer::UnlimitedWeight);
	TestEqual(TEXT("Existing nearly full stash stack"), F.State().Stash.TryAddAll(FPDItemInstance::MakeNew(AmmoId, 55), *F.Catalog), EPDItemContainerResult::Success);
	FPDInventoryCommand Command; Command.Type = EPDInventoryCommandType::StoreAllInStash; Command.ExpectedRevision = F.Inventory->GetRevision();
	const auto Result = F.Execute(Command);
	TestEqual(TEXT("Bulk commits the stacks that fit"), Result.Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("One stack moved"), Result.AffectedStacks, 1);
	TestEqual(TEXT("One stack remains"), Result.RemainingStacks, 1);
	TestNotNull(TEXT("Full-stash remainder stays in bag"), F.Inventory->GetContainer().FindByInstanceId(Cargo.InstanceId));
	TestEqual(TEXT("Existing stack filled without duplication"), F.Inventory->CountInStash(AmmoId), 60);
	TestEqual(TEXT("Equipped item is excluded"), F.Inventory->GetEquipment().FindBySlot(0)->InstanceId, Gear.InstanceId);
	TestEqual(TEXT("Safe pocket is excluded"), F.Inventory->GetSafePocket().FindBySlot(0)->InstanceId, Pocket.InstanceId);
	TestEqual(TEXT("Repeated old bulk request is stale"), F.Execute(Command).Status, EPDInventoryCommandStatus::Stale);
	Command.ExpectedRevision = F.Inventory->GetRevision();
	TestEqual(TEXT("Nothing fits reports rejection"), F.Execute(Command).Status, EPDInventoryCommandStatus::Rejected);
	TestNotNull(TEXT("Rejected bulk retains cargo"), F.Inventory->GetContainer().FindByInstanceId(Cargo.InstanceId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDQuestMaterialStoresTest, "PADO.Inventory.Quest.MaterialStores",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDQuestMaterialStoresTest::RunTest(const FString&)
{
	using namespace PDInventoryActionTests;
	FFixture F;
	for (int32 Needed : {5, 15, 25, 31})
	{
		FPDPersonalItemSnapshot Seed;
		Seed.Inventory = {Entry(0, FPDItemInstance::MakeNew(AmmoId, 10))};
		Seed.Stash = {Entry(83, FPDItemInstance::MakeNew(AmmoId, 10))};
		Seed.SafePocket = {Entry(0, FPDItemInstance::MakeNew(AmmoId, 10))};
		TestTrue(TEXT("Quest stores restored"), F.Inventory->ServerApplySnapshot(Seed, F.Error));
		TestEqual(TEXT("Quest ownership includes all three stores"), F.Inventory->CountForQuestSubmission(AmmoId), 30);
		FPDInventoryServiceTransaction T; T.ExpectedRevision = F.Inventory->GetRevision();
		T.Consume.Add(AmmoId, Needed); T.bConsumeQuestSafePocket = true;
		bool Stash = false;
		const auto Applied = F.Inventory->ServerApplyServiceTransaction(T, Stash);
		TestEqual(TEXT("Only available requirements commit"), Applied, Needed <= 30 ? EPDItemContainerResult::Success : EPDItemContainerResult::NotEnoughQuantity);
		TestEqual(TEXT("Bag is consumed first"), F.Inventory->CountByItemId(AmmoId), Needed <= 30 ? FMath::Max(0, 10 - Needed) : 10);
		TestEqual(TEXT("Stash is consumed second"), F.Inventory->CountInStash(AmmoId), Needed <= 30 ? FMath::Clamp(20 - Needed, 0, 10) : 10);
		TestEqual(TEXT("Protected pocket is consumed last; failure preserves it"), F.Inventory->GetSafePocket().CountByItemId(AmmoId), Needed <= 30 ? FMath::Min(30 - Needed, 10) : 10);
	}
	FPDInventoryServiceTransaction Craft; Craft.ExpectedRevision = F.Inventory->GetRevision(); Craft.Consume.Add(AmmoId, 21);
	bool Stash = false;
	TestEqual(TEXT("Ordinary crafting cannot consume the protected pocket"), F.Inventory->ServerApplyServiceTransaction(Craft, Stash), EPDItemContainerResult::NotEnoughQuantity);
	TestEqual(TEXT("Rejected non-quest consumption is atomic"), F.Inventory->CountForQuestSubmission(AmmoId), 30);
	Craft.bConsumeQuestSafePocket = true; Craft.Grant.Add(FPDItemInstance::MakeNew(FGameplayTag(), 1));
	TestEqual(TEXT("Invalid reward cancels the whole submission plan"), F.Inventory->ServerApplyServiceTransaction(Craft, Stash), EPDItemContainerResult::InvalidRequest);
	TestEqual(TEXT("Failed reward preserves materials in every store"), F.Inventory->CountForQuestSubmission(AmmoId), 30);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryKnownDepositTest, "PADO.Inventory.Actions.KnownDepositIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryKnownDepositTest::RunTest(const FString&)
{
	using namespace PDInventoryActionTests;
	for (bool bCorpse : {false, true})
	for (int32 Surface = 0; Surface < 3; ++Surface)
	{
		FFixture F;
		auto* Loot=F.MakeLoot(bCorpse,3);
		const auto Unknown=Surface==1 ? Weapon() : FPDItemInstance::MakeNew(AmmoId,10);
		const auto Own=Surface==1 ? Weapon() : FPDItemInstance::MakeNew(AmmoId,5);
		Loot->ServerAddItem(Unknown); Loot->ServerBeginViewing(F.Viewer);
		auto& From=Surface==0 ? F.State().Container : Surface==1 ? F.State().Equipment : F.State().SafePocket;
		From.TryAddAll(Own,*F.Catalog);
		const auto Type=Surface==0 ? EPDInventoryCommandType::PutIntoContainer : Surface==1 ? EPDInventoryCommandType::PutEquipmentIntoContainer : EPDInventoryCommandType::TransferSafePocket;
		auto Put=PDInventoryUICommands::MakeCommand(Type,Own,0);Put.ExpectedContainer=Loot;
		if(Surface==2) {Put.SourceLocation=EPDInventoryLocation::SafePocket;Put.TargetLocation=EPDInventoryLocation::LootContainer;}
		TestEqual(TEXT("Known deposit works in boxes and corpses"),F.Execute(Put,Loot).Status,EPDInventoryCommandStatus::Applied);
		TestFalse(TEXT("Existing identical loot remains unidentified"),Loot->IsRevealedFor(F.Viewer,Unknown.InstanceId));
		TestTrue(TEXT("Only the deposited instance is known"),Loot->IsRevealedFor(F.Viewer,Own.InstanceId));
		TestEqual(TEXT("Unidentified stack was not silently merged"),Loot->GetContainer().FindByInstanceId(Unknown.InstanceId)->Quantity,Unknown.Quantity);
		TestEqual(TEXT("Both amounts are preserved"),Loot->GetContainer().CountByItemId(Own.ItemId),Own.Quantity+Unknown.Quantity);
		auto* Other=PDCharacterTestUtils::SpawnPlayerCharacter(F.World,FVector(0,100,0));
		TestFalse(TEXT("Depositing does not reveal items to another viewer"),Loot->IsRevealedFor(Other->GetPlayerState(),Own.InstanceId));
	}
	{
		FFixture F;auto* Loot=F.MakeLoot(false,1);
		const auto Unknown=FPDItemInstance::MakeNew(AmmoId,10), Own=FPDItemInstance::MakeNew(AmmoId,5);
		Loot->ServerAddItem(Unknown);Loot->ServerBeginViewing(F.Viewer);F.Inventory->ServerAddItem(Own);
		auto Put=PDInventoryUICommands::MakeCommand(EPDInventoryCommandType::PutIntoContainer,Own,0);Put.ExpectedContainer=Loot;
		TestEqual(TEXT("Full unknown destination rejects instead of exposing its stack"),F.Execute(Put,Loot).Status,EPDInventoryCommandStatus::Rejected);
		TestEqual(TEXT("Rejected deposit keeps the player's items"),F.Inventory->CountByItemId(AmmoId),5);
		TestFalse(TEXT("Rejected deposit does not complete investigation"),Loot->IsRevealedFor(F.Viewer,Unknown.InstanceId));
		Loot->ServerRevealItemsFor(F.Viewer,{Unknown.InstanceId});
		TestEqual(TEXT("An actually investigated destination can merge"),F.Execute(Put,Loot).Status,EPDInventoryCommandStatus::Applied);
		TestEqual(TEXT("Known merge preserves the destination identity and total"),Loot->GetContainer().FindByInstanceId(Unknown.InstanceId)->Quantity,15);
	}
	{
		FFixture F;auto* Loot=F.MakeLoot(false,4);
		const auto Unknown=FPDItemInstance::MakeNew(AmmoId,10), Gun=Weapon();
		Loot->ServerAddItem(Unknown);Loot->ServerAddItem(Gun);Loot->ServerBeginViewing(F.Viewer);Loot->ServerRevealItemsFor(F.Viewer,{Gun.InstanceId});
		auto Unload=PDInventoryUICommands::MakeCommand(EPDInventoryCommandType::UnloadAmmoInContainer,Gun,1);Unload.ExpectedContainer=Loot;
		TestEqual(TEXT("Unloading in a container uses the same known-insertion rule"),F.Execute(Unload,Loot).Status,EPDInventoryCommandStatus::Applied);
		TestFalse(TEXT("Unloading cannot identify existing ammunition"),Loot->IsRevealedFor(F.Viewer,Unknown.InstanceId));
		TestEqual(TEXT("Unknown rounds are untouched"),Loot->GetContainer().FindByInstanceId(Unknown.InstanceId)->Quantity,10);
		TestEqual(TEXT("Unloaded rounds are conserved"),Loot->GetContainer().CountByItemId(AmmoId),17);
	}
	return true;
}

#endif
