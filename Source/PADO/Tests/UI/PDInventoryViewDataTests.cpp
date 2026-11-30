// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "UI/Inventory/PDInventoryUICommands.h"
#include "UI/Inventory/PDInventoryViewData.h"

namespace PDInventoryViewDataTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AmmoId, "Test.UI.InventoryViewData.Ammo");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(FoodId, "Test.UI.InventoryViewData.Food");

	FPDItemContainerEntry Entry(FGameplayTag Id, int32 Slot, int32 Quantity)
	{
		FPDItemContainerEntry Result;
		Result.SlotIndex = Slot;
		Result.Item = FPDItemInstance::MakeNew(Id, Quantity);
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryViewDataSlotsTest, "PADO.UI.Inventory.ViewData.SlotsAndSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryViewDataSlotsTest::RunTest(const FString&)
{
	using namespace PDInventoryViewDataTests;
	const TArray<FPDItemContainerEntry> Entries = {Entry(AmmoId, 83, 10), Entry(AmmoId, 81, 4), Entry(FoodId, 7, 2)};
	const auto Full = PDInventoryViewData::MakeEntries(Entries, EPDInventoryLocation::Stash, 0, 120);
	if (!TestEqual(TEXT("Sparse stash keeps every stack"), Full.Items.Num(), Entries.Num())) return false;
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		const auto& Row = Full.Items[Index];
		TestEqual(TEXT("Actual slot is retained"), Row.SlotIndex, Entries[Index].SlotIndex);
		TestEqual(TEXT("Unfiltered position matches the source slot"), Row.DisplayIndex, Row.SlotIndex);
		TestEqual(TEXT("Source location is retained"), Row.Location, EPDInventoryLocation::Stash);
		TestTrue(TEXT("Item identity and quantity are retained"), Row.SourceItem == Entries[Index].Item);
	}
	const auto Unlimited = PDInventoryViewData::MakeEntries(Entries, EPDInventoryLocation::Inventory, 0, 0);
	TestEqual(TEXT("Unlimited grids add an empty row after the last stack"), Unlimited.GetDisplaySlotCount(5), 90);
	TestEqual(TEXT("An empty unlimited grid keeps one empty row"), FPDInventoryGridViewData().GetDisplaySlotCount(5), 5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryViewDataSearchTest, "PADO.UI.Inventory.ViewData.SearchAndIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryViewDataSearchTest::RunTest(const FString&)
{
	using namespace PDInventoryViewDataTests;
	UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
	TArray<UPDItemDefinition*> Definitions;
	for (FGameplayTag Id : {FGameplayTag(AmmoId), FGameplayTag(FoodId)})
	{
		auto* Definition = NewObject<UPDItemDefinition>(Catalog);
		Definition->ItemId = Id;
		Definition->MaxStackSize = 20;
		Definitions.Add(Definition);
	}
	FString Error;
	if (!TestTrue(TEXT("Catalog initialized"), Catalog->Initialize(Definitions, Error))) return false;
	FPDItemContainer Stash(120, 0);
	const auto Later = Entry(AmmoId, 83, 10);
	const auto Earlier = Entry(AmmoId, 7, 4);
	if (!TestTrue(TEXT("Sparse stash restored"), Stash.TryRestore({Later, Entry(FoodId, 1, 2), Earlier}, *Catalog, Error))) return false;
	// No world catalog: the same production fallback searches the ItemId display name.
	const auto Search = PDInventoryViewData::MakeStash(Stash, nullptr, TEXT(" aMmO "));
	if (!TestEqual(TEXT("Search spans all storage slots"), Search.Items.Num(), 2)) return false;
	TestTrue(TEXT("Search result is marked as filtered"), Search.bFiltered);
	TestEqual(TEXT("First match uses source slot order"), Search.Items[0].SlotIndex, 7);
	TestEqual(TEXT("Later match keeps the actual slot"), Search.Items[1].SlotIndex, 83);
	TestEqual(TEXT("Later match is packed into the second display position"), Search.Items[1].DisplayIndex, 1);
	TestTrue(TEXT("Search retains the exact item snapshot"), Search.Items[1].SourceItem == Later.Item);
	const auto Empty = PDInventoryViewData::MakeStash(Stash, nullptr, TEXT("no matches"));
	TestTrue(TEXT("Empty results remain a search view"), Empty.bFiltered && Empty.Items.IsEmpty());
	TestEqual(TEXT("Empty search still has a drawable cell"), Empty.GetDisplaySlotCount(5), 1);
	const auto Cleared = PDInventoryViewData::MakeStash(Stash, nullptr, TEXT("  "));
	TestFalse(TEXT("Whitespace clears the search view"), Cleared.bFiltered);
	TestEqual(TEXT("Clearing search restores capacity"), Cleared.GetDisplaySlotCount(5), 120);
	TestEqual(TEXT("Source quantity is unchanged after filtering"), Stash.FindBySlot(83)->Quantity, 10);
	TestEqual(TEXT("Valid identities survive area and position changes"), PDInventoryViewData::MakeStackId(Later.Item, 83, true),
		PDInventoryViewData::MakeStackId(Later.Item, 2, false));
	FPDItemInstance Legacy;
	TestEqual(TEXT("Legacy bag identity is preserved"), PDInventoryViewData::MakeStackId(Legacy, 7), FName(TEXT("Slot.7")));
	TestEqual(TEXT("Legacy stash identity is preserved"), PDInventoryViewData::MakeStackId(Legacy, 7, true), FName(TEXT("Stash.7")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryUICommandsTest, "PADO.UI.Inventory.ViewData.CommandExpectations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryUICommandsTest::RunTest(const FString&)
{
	using namespace PDInventoryViewDataTests;
	const auto Source = Entry(AmmoId, 83, 10);
	const auto Target = Entry(AmmoId, 84, 2);
	for (bool bStash : {false, true})
	{
		const auto Move = PDInventoryUICommands::MakeSlotMoveCommand(Source.Item, 83, nullptr, 84, bStash, false);
		TestEqual(TEXT("Empty target moves"), Move.Type, bStash ? EPDInventoryCommandType::MoveInStash : EPDInventoryCommandType::Move);
		TestFalse(TEXT("Empty target has no expected identity"), Move.ExpectedTargetId.IsValid());
		const auto Merge = PDInventoryUICommands::MakeSlotMoveCommand(Source.Item, 83, &Target.Item, 84, bStash, true);
		TestEqual(TEXT("Compatible occupied target merges"), Merge.Type, bStash ? EPDInventoryCommandType::MergeInStash : EPDInventoryCommandType::Merge);
		const auto Swap = PDInventoryUICommands::MakeSlotMoveCommand(Source.Item, 83, &Target.Item, 84, bStash, false);
		TestEqual(TEXT("Other occupied targets swap"), Swap.Type, bStash ? EPDInventoryCommandType::SwapInStash : EPDInventoryCommandType::Swap);
		const auto Forced = PDInventoryUICommands::MakeSlotMoveCommand(Source.Item, 83, &Target.Item, 84, bStash, true, true);
		TestEqual(TEXT("Ctrl forces swap even when merging is possible"), Forced.Type, Swap.Type);
		TestEqual(TEXT("Source identity protects against stale requests"), Merge.ExpectedSourceId, Source.Item.InstanceId);
		TestEqual(TEXT("Source expectation uses the actual stack quantity"), Merge.ExpectedSourceQuantity, 10);
		TestEqual(TEXT("Target identity protects against stale requests"), Merge.ExpectedTargetId, Target.Item.InstanceId);
		TestEqual(TEXT("Source slot stays actual, not the display index"), Merge.SourceSlot, 83);
		TestEqual(TEXT("Target slot stays actual"), Merge.TargetSlot, 84);
		const auto Transfer = PDInventoryUICommands::MakeStashTransferCommand(Source.Item, 83, 2, bStash);
		TestEqual(TEXT("Cross-area command direction is preserved"), Transfer.Type, bStash ? EPDInventoryCommandType::TakeFromStash : EPDInventoryCommandType::PutIntoStash);
		TestFalse(TEXT("Cross-area auto-placement does not expect a target stack"), Transfer.ExpectedTargetId.IsValid());
		TestEqual(TEXT("Transfer expects the complete source quantity"), Transfer.ExpectedSourceQuantity, 10);
	}
	return true;
}

#endif
