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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryViewDataReservationsTest, "PADO.UI.Inventory.ViewData.ReservationsAndSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryViewDataReservationsTest::RunTest(const FString&)
{
	using namespace PDInventoryViewDataTests;
	const TArray<FPDItemContainerEntry> Entries = {Entry(AmmoId, 83, 10), Entry(AmmoId, 81, 4), Entry(FoodId, 7, 2)};
	const TMap<int32, int32> Reserved = {{83, 3}, {81, 4}};
	const auto Sale = PDInventoryViewData::MakeEntries(Entries, EPDInventoryLocation::Stash, 80, 40, &Reserved);
	if (!TestEqual(TEXT("Page excludes earlier slots and fully reserved stacks"), Sale.Items.Num(), 1)) return false;
	const auto& Row = Sale.Items[0];
	TestEqual(TEXT("Actual slot is retained"), Row.SlotIndex, 83);
	TestEqual(TEXT("Page-relative position is separate"), Row.DisplayIndex, 3);
	TestEqual(TEXT("Source location is retained"), Row.Location, EPDInventoryLocation::Stash);
	TestTrue(TEXT("The full source snapshot is unchanged"), Row.SourceItem == Entries[0].Item);
	TestEqual(TEXT("Sale shows only the unreserved remainder"), Row.GetDisplayItem().Quantity, 7);
	TestEqual(TEXT("A display copy does not change the source quantity"), Row.SourceItem.Quantity, 10);
	const auto Main = PDInventoryViewData::MakeEntries(Entries, EPDInventoryLocation::Stash, 80, 40);
	TestEqual(TEXT("A sibling view has its own reservation context"), Main.Items.Num(), 2);
	TestEqual(TEXT("The main view still shows the actual quantity"), Main.Items[0].VisibleQuantity, 10);
	TestEqual(TEXT("The backing entries have not changed"), Entries[0].Item.Quantity, 10);
	const TMap<int32, int32> AllReserved = {{83, 10}, {81, 4}, {7, 2}};
	const auto Hidden = PDInventoryViewData::MakeEntries(Entries, EPDInventoryLocation::Inventory, 0, 0, &AllReserved);
	TestTrue(TEXT("Fully reserved stacks leave empty slots"), Hidden.Items.IsEmpty());
	TestEqual(TEXT("Hiding stacks keeps unlimited-grid geometry stable"), Hidden.GetDisplaySlotCount(5), 90);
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
	if (!TestEqual(TEXT("Search spans all pages"), Search.Items.Num(), 2)) return false;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryViewDataPagesTest, "PADO.UI.Inventory.ViewData.PageBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryViewDataPagesTest::RunTest(const FString&)
{
	TestEqual(TEXT("Zero-capacity stash keeps one page"), PDInventoryViewData::GetPageCount(0, 40), 1);
	TestEqual(TEXT("A partial page is included"), PDInventoryViewData::GetPageCount(81, 40), 3);
	int32 First = INDEX_NONE;
	int32 Count = INDEX_NONE;
	PDInventoryViewData::GetPageRange(81, 40, 99, First, Count);
	TestEqual(TEXT("Oversized page clamps to the last page"), First, 80);
	TestEqual(TEXT("Last page has only the remaining capacity"), Count, 1);
	PDInventoryViewData::GetPageRange(81, 40, -1, First, Count);
	TestEqual(TEXT("Negative page clamps to the beginning"), First, 0);
	TestEqual(TEXT("First page has the configured capacity"), Count, 40);
	PDInventoryViewData::GetPageRange(0, 0, 0, First, Count);
	TestEqual(TEXT("Invalid page size keeps one drawable cell"), Count, 1);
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
