// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Components/CanvasPanel.h"
#include "Components/PanelWidget.h"
#include "Components/SizeBox.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDStashPageTabsWidget.h"
#include "UI/NPC/PDTradeInventoryViewModel.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/PDTradeDragDropOperation.h"
#include "UI/NPC/Widget/PDTradeInventoryPanel.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"

namespace PDTradeInventoryViewModelTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MaterialId, "Test.UI.TradeInventoryViewModel.Material");

	FPDItemContainerEntry Entry(const int32 Slot, const int32 Quantity)
	{
		FPDItemContainerEntry Value;
		Value.SlotIndex = Slot;
		Value.Item = FPDItemInstance::MakeNew(MaterialId, Quantity);
		return Value;
	}

	FPDTradeSnapshot Snapshot(const UPDInventoryComponent& Source, const int64 Revision = 1)
	{
		FPDTradeSnapshot Value;
		Value.ShopId = TEXT("Test.TradeInventory");
		Value.Revision = Revision;
		for (const bool bStash : {false, true})
		{
			for (const auto& Row : bStash ? Source.GetStashEntries() : Source.GetEntries())
			{
				auto& Stack = Value.SellableStacks.AddDefaulted_GetRef();
				Stack.EntryId = PDInventoryViewData::MakeStackId(Row.Item, Row.SlotIndex, bStash);
				Stack.ItemId = Row.Item.ItemId.GetTagName();
				Stack.AvailableQuantity = Row.Item.Quantity;
				Stack.Item = Row.Item;
			}
		}
		return Value;
	}

	struct FContext
	{
		FWorldContext* WorldContext = nullptr;
		UWorld* World;
		APDPlayerController* Controller;
		UPDInventoryComponent* Inventory;
		UPDTradeViewModel* Trade;
		UPDTradeInventoryViewModel* Model;
		FPDPersonalItemSnapshot Seed;
		FString Error;

		FContext()
		{
			World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
			auto* State = PDCharacterTestUtils::SpawnPlayerState(World);
			Controller = World->SpawnActor<APDPlayerController>();
			Controller->PlayerState = State;
			Inventory = State->GetInventoryComponent();
			auto* Catalog = NewObject<UPDItemCatalog>(Inventory);
			auto* Definition = NewObject<UPDItemDefinition>(Catalog);
			Definition->ItemId = MaterialId;
			Definition->MaxStackSize = 20;
			check(Catalog->Initialize({Definition}, Error));
			Inventory->SetCatalogOverride(Catalog);
			Seed.Inventory = {Entry(0, 10), Entry(3, 2)};
			Seed.Stash = {Entry(7, 4), Entry(83, 10)};
			check(Inventory->ServerApplySnapshot(Seed, Error));
			Trade = NewObject<UPDTradeViewModel>();
			Trade->AddToRoot();
			check(Trade->SetSnapshot(Snapshot(*Inventory)));
			Model = NewObject<UPDTradeInventoryViewModel>();
			Model->AddToRoot();
			Model->SetInventory(Inventory);
			Model->SetCommands(Controller->GetInventoryCommandComponent());
			Model->SetTradeViewModel(Trade);
			Model->Open(nullptr);
		}
		~FContext()
		{
			Model->Close();
			Model->OnInventoryChanged.Clear();
			Model->OnDataChanged.Clear();
			Model->OnSelectionChanged.Clear();
			Model->RemoveFromRoot();
			Trade->RemoveFromRoot();
			PDTestWorldUtils::DestroyTestWorld(World);
		}
		FName BagId() const { return PDInventoryViewData::MakeStackId(Seed.Inventory[0].Item, 0); }
		FName StashId() const { return PDInventoryViewData::MakeStackId(Seed.Stash[1].Item, 83, true); }
	};
	UPDInventoryItemWidget* FirstTile(UPDInventorySlotGridWidget* Grid)
	{
		auto* Canvas = Grid ? Cast<UCanvasPanel>(Grid->GetWidgetFromName(TEXT("Canvas_Items"))) : nullptr;
		if (Canvas) for (UWidget* Child : Canvas->GetAllChildren()) if (auto* Tile = Cast<UPDInventoryItemWidget>(Child)) return Tile;
		return nullptr;
	}
	UPDInventorySlotGridWidget* BagGrid(UPDTradeInventoryPanel* Panel)
	{
		auto* Body = Cast<UPanelWidget>(PDNPCDesigner::FindWidget(Panel, TEXT("TradeInventoryBody")));
		if (Body) for (UWidget* Child : Body->GetAllChildren()) if (auto* Grid = Cast<UPDInventorySlotGridWidget>(Child)) return Grid;
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradeInventoryVMProjectionTest, "PADO.UI.Trade.InventoryViewModel.ReservationsAndMove",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradeInventoryVMProjectionTest::RunTest(const FString&)
{
	using namespace PDTradeInventoryViewModelTests;
	FContext C;
	TestTrue(TEXT("NPC content is prepared without any widget"), C.Model->ViewData.bReady);
	TestTrue(TEXT("Sale reservation succeeds"), C.Trade->AddSellItem(C.BagId(), 3));
	const auto Row = C.Model->ViewData.Bag.Items[0];
	TestEqual(TEXT("A sale reservation reduces only the displayed quantity"), Row.VisibleQuantity, 7);
	TestEqual(TEXT("The real source quantity remains intact"), Row.SourceItem.Quantity, 10);
	TestEqual(TEXT("Reservation maps to the real bag slot"), C.Model->GetReservedQuantities().FindRef(0), 3);
	TestTrue(TEXT("Fully reserving the rest succeeds"), C.Trade->SetSellQuantity(C.BagId(), 10));
	TestEqual(TEXT("Fully reserved stacks leave an empty tile position"), C.Model->ViewData.Bag.Items.Num(), 1);
	C.Trade->SetSellQuantity(C.BagId(), 3);
	TestTrue(TEXT("Move uses the full source expectation despite a reduced sale tile"), C.Model->SubmitMove(EPDTradeDragSource::Inventory, 0, EPDTradeDragSource::Inventory, 5));
	const auto* Moved = C.Inventory->GetContainer().FindBySlot(5);
	if (!TestNotNull(TEXT("Actual host command moved the stack"), Moved)) return false;
	TestEqual(TEXT("Actual moved quantity is ten, not seven"), Moved->Quantity, 10);
	TestEqual(TEXT("Reservation follows stable identity to the new source slot"), C.Model->GetReservedQuantities().FindRef(5), 3);
	TestFalse(TEXT("Sale area is not a real inventory move destination"), C.Model->SubmitMove(EPDTradeDragSource::Inventory, 5, EPDTradeDragSource::Sale, 0));
	TestFalse(TEXT("Negative destination slots are rejected"), C.Model->SubmitMove(EPDTradeDragSource::Inventory, 5, EPDTradeDragSource::Inventory, -2));
	TestTrue(TEXT("Same real slot remains a no-op"), C.Model->SubmitMove(EPDTradeDragSource::Inventory, 5, EPDTradeDragSource::Inventory, 5));
	C.Model->Close();
	TestFalse(TEXT("Closed panels cannot issue new inventory moves"), C.Model->SubmitMove(EPDTradeDragSource::Inventory, 5, EPDTradeDragSource::Inventory, 6));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradeInventoryVMLifecycleTest, "PADO.UI.Trade.InventoryViewModel.SourceLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradeInventoryVMLifecycleTest::RunTest(const FString&)
{
	using namespace PDTradeInventoryViewModelTests;
	FContext C;
	int32 DataChanges = 0;
	C.Model->OnDataChanged.AddLambda([&](bool) { ++DataChanges; });
	C.Model->Open(nullptr);
	C.Model->Open(nullptr);
	DataChanges = 0;
	C.Inventory->OnInventoryChanged.Broadcast();
	TestEqual(TEXT("Repeated open does not duplicate the inventory subscription"), DataChanges, 1);
	C.Trade->AddSellItem(C.BagId(), 3);
	C.Model->Close();
	const int32 BeforeClosedEvents = DataChanges;
	C.Inventory->OnInventoryChanged.Broadcast();
	C.Trade->SetSellQuantity(C.BagId(), 4);
	TestEqual(TEXT("Close detaches inventory and sale-draft subscriptions"), DataChanges, BeforeClosedEvents);
	C.Model->Open(nullptr);
	TestEqual(TEXT("Reopen refreshes the same draft source"), C.Model->GetReservedQuantities().FindRef(0), 4);

	auto* ReplacementTrade = NewObject<UPDTradeViewModel>(C.Model);
	ReplacementTrade->SetSnapshot(Snapshot(*C.Inventory));
	ReplacementTrade->AddSellItem(C.BagId(), 2);
	C.Model->SetTradeViewModel(ReplacementTrade);
	const int32 BeforeOldTrade = DataChanges;
	C.Trade->SetSellQuantity(C.BagId(), 5);
	TestEqual(TEXT("Replaced trade models no longer redraw this panel"), DataChanges, BeforeOldTrade);
	TestEqual(TEXT("Only the replacement draft determines reservations"), C.Model->GetReservedQuantities().FindRef(0), 2);
	C.Model->SetStashPage(1);
	auto* OtherState = PDCharacterTestUtils::SpawnPlayerState(C.World);
	auto* OtherInventory = OtherState->GetInventoryComponent();
	C.Model->SetInventory(OtherInventory);
	TestEqual(TEXT("Changing the inventory context resets its old page"), C.Model->ViewData.StashPage, 0);
	const int32 BeforeOldInventory = DataChanges;
	C.Inventory->OnInventoryChanged.Broadcast();
	TestEqual(TEXT("Old inventories no longer redraw this panel"), DataChanges, BeforeOldInventory);
	TestTrue(TEXT("New source content replaces the previous tiles"), C.Model->ViewData.Bag.Items.IsEmpty());
	C.Model->SetInventory(nullptr);
	TestFalse(TEXT("Missing source returns to loading state"), C.Model->ViewData.bReady);
	TestTrue(TEXT("Missing source clears both grids"), C.Model->ViewData.Bag.Items.IsEmpty() && C.Model->ViewData.Stash.Items.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradeInventoryVMPageTest, "PADO.UI.Trade.InventoryViewModel.PagesAndSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradeInventoryVMPageTest::RunTest(const FString&)
{
	using namespace PDTradeInventoryViewModelTests;
	FContext C;
	auto* Other = NewObject<UPDTradeInventoryViewModel>(C.Model);
	Other->SetInventory(C.Inventory);
	Other->Open(nullptr);
	const int32 PageSize = GetDefault<UPDInventoryUISettings>()->StashPageSize;
	C.Model->SetStashPage(99);
	TestEqual(TEXT("NPC page clamps to its capacity"), C.Model->ViewData.StashPage, C.Model->ViewData.StashPageCount - 1);
	TestEqual(TEXT("A sibling panel keeps its own page"), Other->ViewData.StashPage, 0);
	Other->Close();
	C.Model->SetStashPage(83 / PageSize);
	const auto* Row = C.Model->ViewData.Stash.Items.FindByPredicate([](const auto& Item) { return Item.SlotIndex == 83; });
	if (!TestNotNull(TEXT("Paged projection finds the real stash stack"), Row)) return false;
	TestEqual(TEXT("Page-relative position is separate from the real source slot"), Row->DisplayIndex, 83 % PageSize);
	C.Model->SetDirectSelectionMode(true);
	C.Trade->SetMode(EPDTradeMode::Sell);
	int32 FullChanges = 0;
	C.Model->OnDataChanged.AddLambda([&](bool StashOnly) { if (!StashOnly) ++FullChanges; });
	C.Trade->AddSellItem(C.StashId(), 3);
	TestEqual(TEXT("Direct selection maps to the actual stash slot"), C.Model->SelectedStashSlot, 83);
	TestEqual(TEXT("Direct selection clears the other grid"), C.Model->SelectedBagSlot, INDEX_NONE);
	TestTrue(TEXT("Direct selection does not reserve/hide owned items"), C.Model->GetReservedStashQuantities().IsEmpty());
	TestEqual(TEXT("Selection changes do not rebuild the pressed tiles"), FullChanges, 0);
	C.Trade->SetMode(EPDTradeMode::Buy);
	TestEqual(TEXT("Buying clears the sale selection highlight"), C.Model->SelectedStashSlot, INDEX_NONE);
	C.Model->SetDirectSelectionMode(false);
	TestEqual(TEXT("Switching back restores sale reservation projection"), C.Model->GetReservedStashQuantities().FindRef(83), 3);
	C.Model->SetStashPage(0);
	TestEqual(TEXT("Page changes update only stash content"), FullChanges, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradeInventoryVMReconcileTest, "PADO.UI.Trade.InventoryViewModel.DraftRefreshOrdering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradeInventoryVMReconcileTest::RunTest(const FString&)
{
	using namespace PDTradeInventoryViewModelTests;
	FContext C;
	C.Trade->AddSellItem(C.BagId(), 3);
	int64 Revision = 1;
	C.Model->OnInventoryChanged.AddLambda([&](const UPDInventoryComponent& Inventory) { C.Trade->SetSnapshot(Snapshot(Inventory, ++Revision)); });
	int32 Updates = 0;
	C.Model->OnDataChanged.AddLambda([&](bool) { ++Updates; TestTrue(TEXT("Observers receive a reconciled draft, not a transient stale reservation"), C.Trade->SellLines.IsEmpty() && C.Model->GetReservedQuantities().IsEmpty()); });
	C.Seed.Inventory.RemoveAt(0);
	TestTrue(TEXT("A real source change is applied"), C.Inventory->ServerApplySnapshot(C.Seed, C.Error));
	TestEqual(TEXT("Synchronous snapshot refresh publishes one final projection"), Updates, 1);
	TestEqual(TEXT("Removed stacks disappear from the prepared bag"), C.Model->ViewData.Bag.Items.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradeInventoryVMWidgetTest, "PADO.UI.Trade.InventoryViewModel.ExistingWidgets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradeInventoryVMWidgetTest::RunTest(const FString&)
{
	using namespace PDTradeInventoryViewModelTests;
	FContext C;
	auto* Panel = CreateWidget<UPDTradeInventoryPanel>(C.World);
	if (!TestNotNull(TEXT("Existing NPC inventory panel"), Panel)) return false;
	Panel->SetInventory(C.Inventory);
	Panel->SetTradeViewModel(C.Trade);
	Panel->SetDirectSelectionMode(true);
	const auto SlateWidget = Panel->TakeWidget();
	auto* Model = Panel->GetInventoryViewModel();
	if (!TestNotNull(TEXT("Panel owns its presentation model"), Model)) return false;
	TestTrue(TEXT("Panel model is not shared with another context"), Model != C.Model && Model->GetOuter() == Panel);
	TestEqual(TEXT("Existing NPC layout class is reused"), Panel->LayoutClass->GetPathName(), FString(TEXT("/Game/PADO/UI/NPC/WBP_NPCInventoryView.WBP_NPCInventoryView_C")));
	auto* Grid = BagGrid(Panel);
	if (!TestNotNull(TEXT("Existing common bag grid is assembled"), Grid)) return false;
	TestEqual(TEXT("NPC uses the configured shared grid WBP"), Grid->GetClass(), GetDefault<UPDInventoryUISettings>()->MainPresentation.LoadSynchronous()->GridClass.LoadSynchronous());
	auto* Tile = FirstTile(Grid);
	if (!TestNotNull(TEXT("Existing item tile shows prepared data"), Tile)) return false;
	C.Trade->SetMode(EPDTradeMode::Sell);
	C.Trade->AddSellItem(PDInventoryViewData::MakeStackId(Tile->GetItem(), Tile->GetSlotIndex()), 1);
	TestTrue(TEXT("Selection preserves the pressed tile for dragging"), FirstTile(Grid) == Tile);
	Panel->SetStashPage(1);
	TestTrue(TEXT("Stash tab changes preserve the bag tile too"), FirstTile(Grid) == Tile);
	auto* Host = Cast<USizeBox>(PDNPCDesigner::FindWidget(Panel, TEXT("StashTabsHost")));
	auto* Tabs = Host ? Cast<UPDStashPageTabsWidget>(Host->GetContent()) : nullptr;
	if (!TestNotNull(TEXT("Existing stash controls WBP is reused"), Tabs)) return false;
	TestEqual(TEXT("Existing controls receive the model page"), Tabs->GetSelectedPage(), Model->ViewData.StashPage);
	TestEqual(TEXT("Existing controls keep their configured class"), Tabs->GetClass(), GetDefault<UPDInventoryUISettings>()->StashControlsClass.LoadSynchronous());
	Panel->SetInventory(nullptr);
	TestNull(TEXT("Losing the source clears old bag tiles in the existing WBP"), FirstTile(Grid));
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradeInventoryVMDragTest, "PADO.UI.Trade.InventoryViewModel.DragSourceChanges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradeInventoryVMDragTest::RunTest(const FString&)
{
	using namespace PDTradeInventoryViewModelTests;
	FContext C;
	auto* Panel = CreateWidget<UPDTradeInventoryPanel>(C.World);
	Panel->SetInventory(C.Inventory); Panel->SetCommands(C.Controller->GetInventoryCommandComponent());
	Panel->SetTradeViewModel(C.Trade);
	const auto Slate = Panel->TakeWidget();
	auto* Model = Panel->GetInventoryViewModel();
	C.Trade->AddSellItem(C.BagId(), 3);
	FPDItemInstance Display = C.Seed.Inventory[0].Item; Display.Quantity = 7;
	auto* Drag = Cast<UPDTradeDragDropOperation>(Panel->MakeDrag(Display, 0, EPDTradeDragSource::Inventory));
	if (!TestNotNull(TEXT("Production tile drag captures its real source"), Drag)) return false;
	TestEqual(TEXT("Sale drag preview quantity stays seven"), Drag->Quantity, 7);
	TestEqual(TEXT("Move expectation captures the full ten"), Drag->Item.Quantity, 10);
	TestTrue(TEXT("Unchanged source can be used by the trade drop target"), Drag->IsCurrentSource());
	auto* Screen = CreateWidget<UPDNPCTradeWidget>(C.World);
	Screen->SetInventoryWidget(Panel);
	TestTrue(TEXT("Trade drop accepts a captured drag from its current inventory panel"), Screen->CanAcceptInventoryDrag(*Drag));
	auto* ReplacementPanel = CreateWidget<UPDTradeInventoryPanel>(C.World);
	ReplacementPanel->SetInventory(C.Inventory);
	Screen->SetInventoryWidget(ReplacementPanel);
	TestFalse(TEXT("Replacing the NPC panel rejects the previous panel's drag"), Screen->CanAcceptInventoryDrag(*Drag));
	Screen->SetInventoryWidget(Panel);
	auto* LegacyDrag = NewObject<UPDTradeDragDropOperation>(Screen);
	LegacyDrag->StackId = C.BagId(); LegacyDrag->Quantity = 1;
	TestTrue(TEXT("Legacy Blueprint identity-only drags keep the trade model validation path"), Screen->CanAcceptInventoryDrag(*LegacyDrag));
	const auto Drop = [&] { return Model->SubmitDragMove(Drag->Source, Drag->SourceSlot, Drag->Item, Drag->SourceSession, EPDTradeDragSource::Inventory, 5); };
	C.Seed.Inventory[0].Item = FPDItemInstance::MakeNew(MaterialId, 10);
	TestTrue(TEXT("A new stack replaces the same kind and quantity in the original slot"), C.Inventory->ServerApplySnapshot(C.Seed, C.Error));
	const int32 ReplacedRevision = C.Inventory->GetRevision();
	TestFalse(TEXT("Replacement never becomes the old drag's source"), Drag->IsCurrentSource());
	TestFalse(TEXT("Drop rejects the replaced stack before sending a move"), Drop());
	TestEqual(TEXT("Rejected drop changes no inventory state"), C.Inventory->GetRevision(), ReplacedRevision);
	C.Seed.Inventory[0].Item = Drag->Item;
	C.Inventory->ServerApplySnapshot(C.Seed, C.Error);
	C.Seed.Inventory[0].Item.Quantity = 9;
	C.Inventory->ServerApplySnapshot(C.Seed, C.Error);
	TestFalse(TEXT("Changing quantity also invalidates the captured drag"), Drop());
	C.Seed.Inventory[0].Item = Drag->Item;
	C.Inventory->ServerApplySnapshot(C.Seed, C.Error);
	TestTrue(TEXT("Unchanged complete source moves through the existing command component"), Drop());
	const auto* Moved = C.Inventory->GetContainer().FindBySlot(5);
	if (!TestNotNull(TEXT("Real source is moved"), Moved)) return false;
	TestEqual(TEXT("Move keeps real quantity, not sale-preview quantity"), Moved->Quantity, 10);
	TestFalse(TEXT("The old source slot cannot be reused after a move"), Drop());
	auto* Next = Cast<UPDTradeDragDropOperation>(Panel->MakeDrag(*Moved, 5, EPDTradeDragSource::Inventory));
	if (!TestNotNull(TEXT("New drag from moved source"), Next)) return false;
	Model->Close(); Model->Open(nullptr);
	TestFalse(TEXT("Close/reopen invalidates a drag even with identical source data"), Next->IsCurrentSource());
	FPDItemInstance Expected; uint64 Session;
	TestTrue(TEXT("The new session can capture the same source"), Model->CaptureDrag(EPDTradeDragSource::Inventory, 5, Expected, Session));
	auto* Other = PDCharacterTestUtils::SpawnPlayerState(C.World)->GetInventoryComponent();
	Other->SetCatalogOverride(const_cast<UPDItemCatalog*>(C.Inventory->GetCatalog()));
	FPDPersonalItemSnapshot Copy;
	FPDItemContainerEntry Copied; Copied.SlotIndex = 5; Copied.Item = Expected;
	Copy.Inventory.Add(Copied);
	TestTrue(TEXT("A different inventory can contain an identical source snapshot"), Other->ServerApplySnapshot(Copy, C.Error));
	Model->SetInventory(Other);
	TestFalse(TEXT("Changing inventory context invalidates the previous expectation"), Model->IsDragCurrent(EPDTradeDragSource::Inventory, 5, Expected, Session));
	Model->SetInventory(C.Inventory);
	TestTrue(TEXT("Stash drag captures its absolute slot"), Model->CaptureDrag(EPDTradeDragSource::Stash, 83, Expected, Session));
	C.Seed.Inventory.RemoveAt(0);
	C.Inventory->ServerApplySnapshot(C.Seed, C.Error);
	TestTrue(TEXT("Unrelated item changes do not cancel a valid stash drag"), Model->IsDragCurrent(EPDTradeDragSource::Stash, 83, Expected, Session));
	C.Seed.Stash.RemoveAt(1);
	C.Inventory->ServerApplySnapshot(C.Seed, C.Error);
	TestFalse(TEXT("Removed stash source is rejected"), Model->IsDragCurrent(EPDTradeDragSource::Stash, 83, Expected, Session));
	return true;
}

#endif
