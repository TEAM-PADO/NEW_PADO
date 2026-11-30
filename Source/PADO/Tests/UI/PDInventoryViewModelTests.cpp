// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Components/CanvasPanel.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedPlayerInput.h"
#include "EnhancedInputComponent.h"
#include "ICommonInputModule.h"
#include "CommonInputSettings.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/Loot/PDCorpseLootComponent.h"
#include "Inventory/Stash/PDStashAccessComponent.h"
#include "Inventory/Struct/PDInventoryServiceTransaction.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Catalog/PDItemCatalogSubsystem.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryDragDropOperation.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDStashPageTabsWidget.h"
#include "UI/Inventory/ViewModel/PDInventoryViewModel.h"
#include "UI/PDUISubsystem.h"
#include "MVVMSubsystem.h"
#include "View/MVVMView.h"
#include "UObject/UnrealType.h"
#include "Components/SizeBox.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/NamedSlot.h"
#include "Slate/WidgetRenderer.h"
#include "Slate/SObjectWidget.h"
#include "Slate/SceneViewport.h"
#include "Slate/SGameLayerManager.h"
#include "Widgets/SViewport.h"
#include "Widgets/SVirtualWindow.h"
#include "Widgets/SNullWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Input/HittestGrid.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/PDUISettings.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "UI/Common/PDConfirmDialogWidget.h"
#include "UI/Inventory/PDQuantityDialogWidget.h"
#include "UI/Settings/Widget/PDSettingsScreenWidget.h"
#include "UI/Settings/Widget/PDKeyCaptureWidget.h"
#include "Slate/UMGDragDropOp.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "Misc/App.h"
#include "AssetCompilingManager.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/Inventory/PDItemTooltipWidget.h"
#include "UI/Inventory/PDItemActionMenuWidget.h"
#include "UI/Inventory/PDEquipmentPanelWidget.h"
#include "UI/Inventory/PDEquipmentSlotWidget.h"
#include "Components/Button.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "Widgets/SOverlay.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceItemData.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/Common/PDButtonBase.h"
#include "Components/CanvasPanelSlot.h"

namespace PDInventoryControlsTests { bool Capture(const TSharedRef<SWidget>& Slate,const TCHAR* Name,FVector2D Size,float DeltaSeconds); }

/** Only replaces transport in UI tests; inventory state and its change notifications remain real. */
struct FPDInventoryViewModelTestAccess
{
	static void SetSender(UPDInventoryViewModel& Model, TFunction<int32(const FPDInventoryCommand&)> Sender)
	{
		Model.CommandSenderOverride = MoveTemp(Sender);
	}
	static bool Submit(UPDInventoryViewModel& Model, const FPDInventoryCommand& Command) { return Model.Submit(Command); }
	static void ShowStatus(UPDInventoryViewModel& Model, const FText& Text) { Model.ShowStatus(Text); }
};

namespace PDInventoryViewModelTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MaterialId, "Test.UI.InventoryViewModel.Material");

	FPDItemContainerEntry Entry(int32 Slot, int32 Quantity)
	{
		FPDItemContainerEntry Value;
		Value.SlotIndex = Slot;
		Value.Item = FPDItemInstance::MakeNew(MaterialId, Quantity);
		return Value;
	}

	struct FContext
	{
		UGameInstance* Instance;
		ULocalPlayer* Local;
		APDPlayerController* Controller;
		APDPlayerState* State;
		UPDInventoryComponent* Inventory;
		UPDInventoryCommandComponent* Commands;
		UPDInventoryViewModel* Model;
		FPDPersonalItemSnapshot Seed;
		FString Error;

		FContext()
		{
			ICommonInputModule::GetSettings().LoadData();
			Instance = NewObject<UGameInstance>(GEngine);
			Instance->AddToRoot();
			Instance->InitializeStandalone();
			auto* Viewport = NewObject<UGameViewportClient>(GEngine);
			Instance->GetWorldContext()->GameViewport = Viewport;
			Viewport->Init(*Instance->GetWorldContext(), Instance, false);
			Local = Instance->CreateLocalPlayer(0, Error, false);
			check(Local);
			Local->ViewportClient = nullptr;
			Controller = MakeController();
			State = PDCharacterTestUtils::SpawnPlayerState(Instance->GetWorld());
			Controller->PlayerState = State;
			Inventory = State->GetInventoryComponent();
			Commands = Controller->GetInventoryCommandComponent();
			auto* Definition = NewObject<UPDItemDefinition>(Instance);
			Definition->ItemId = MaterialId;
			Definition->MaxStackSize = 20;
			Definition->Weight = 0.1f;
			auto* Catalog = NewObject<UPDItemCatalog>(Instance);
			check(Catalog->Initialize({Definition}, Error));
			Inventory->SetCatalogOverride(Catalog);
			Seed.Inventory = {Entry(0, 10), Entry(3, 2)};
			Seed.Stash = {Entry(83, 10)};
			Seed.SafePocket = {Entry(0, 6)};
			check(Inventory->ServerApplySnapshot(Seed, Error));
			Model = NewObject<UPDInventoryViewModel>(Instance);
			Model->AddToRoot();
			Model->InitializeViewModel(Local);
		}
		APDPlayerController* MakeController()
		{
			if (Local->PlayerController) Local->PlayerController->Player = nullptr;
			auto* Value = Instance->GetWorld()->SpawnActor<APDPlayerController>();
			Value->Player = Local;
			Local->PlayerController = Value;
			Value->SetAsLocalPlayerController();
			bool bRegistered = false;
			for (auto It = Instance->GetWorld()->GetPlayerControllerIterator(); It; ++It) bRegistered |= It->Get() == Value;
			if (!bRegistered) Instance->GetWorld()->AddController(Value);
			return Value;
		}
		~FContext()
		{
			Model->OnDataChanged.Clear();
			FPDInventoryViewModelTestAccess::SetSender(*Model, nullptr);
			Model->DeinitializeViewModel();
			Model->RemoveFromRoot();
			UWorld* World = Instance->GetWorld();
			Instance->Shutdown();
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			Instance->RemoveFromRoot();
		}
		void Result(int32 Id, int32 Revision)
		{
			FPDInventoryCommandResult Value;
			Value.RequestId = Id;
			Value.Revision = Revision;
			Value.Status = EPDInventoryCommandStatus::Applied;
			Commands->OnCommandCompleted.Broadcast(Value);
		}
		void OpenStash()
		{
			auto* Owner = Instance->GetWorld()->SpawnActor<AActor>();
			auto* Access = NewObject<UPDStashAccessComponent>(Owner);
			FindFProperty<FObjectProperty>(Commands->GetClass(), TEXT("OpenedStashAccess"))->SetObjectPropertyValue_InContainer(Commands, Access);
			Commands->OnOpenedContainerChanged.Broadcast();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventorySaleRefreshTest, "PADO.UI.Inventory.SaleRefresh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventorySaleRefreshTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	C.Local->ViewportClient = C.Instance->GetWorldContext()->GameViewport;
	auto* Screen = CreateWidget<UPDInventoryScreenWidget>(C.Controller, GetDefault<UPDInventoryUISettings>()->InventoryScreenClass.LoadSynchronous());
	if (!TestNotNull(TEXT("Inventory screen"), Screen)) return false;
	const auto Slate = Screen->TakeWidget();
	Screen->ActivateWidget();
	C.OpenStash();
	const auto* Cells = CastChecked<UCanvasPanel>(Screen->ExternalGrid->GetWidgetFromName(TEXT("Canvas_Items")));
	const FPDItemContainerEntry& Entry = C.Seed.Stash[0];
	const auto FindTile = [&]() -> const UPDInventoryItemWidget*
	{
		for (const auto* Child : Cells->GetAllChildren())
		{
			if (const auto* Tile = Cast<UPDInventoryItemWidget>(Child); Tile && Tile->GetItem().InstanceId == Entry.Item.InstanceId)
				return Tile;
		}
		return nullptr;
	};
	const auto* OriginalTile = FindTile();
	if (!TestNotNull(TEXT("Stash starts with the stack"), OriginalTile)) return false;
	int32 Remaining = Entry.Item.Quantity;
	for (const int32 Quantity : {3, Entry.Item.Quantity - 3})
	{
		// A sale through the already open supplier can complete without a stash open/close notification.
		Screen->bInventorySalePending = true;
		FPDInventoryServiceTransaction Sale;
		Sale.ExpectedRevision = C.Inventory->GetRevision();
		auto& Removal = Sale.Remove.AddDefaulted_GetRef();
		Removal.bStash = true;
		Removal.SlotIndex = Entry.SlotIndex;
		Removal.InstanceId = Entry.Item.InstanceId;
		Removal.ItemId = Entry.Item.ItemId;
		Removal.Quantity = Quantity;
		bool bDeliveredToStash = false;
		TestEqual(TEXT("Service commits the sale"), C.Inventory->ServerApplyServiceTransaction(Sale, bDeliveredToStash), EPDItemContainerResult::Success);
		Screen->EndInventorySale(FText::GetEmpty());
		TestFalse(TEXT("Inventory accepts input again"), Screen->IsRequestPending());
		Remaining -= Quantity;
		const auto* Tile = FindTile();
		if (Remaining > 0)
		{
			TestTrue(TEXT("Partial sale reuses the stack tile with the confirmed quantity"),
				Tile && Tile == OriginalTile && Tile->GetItem().Quantity == Remaining);
		}
		else TestNull(TEXT("The sold stack is removed when the sale completes"), Tile);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryVMSourceTest, "PADO.UI.Inventory.ViewModel.SourceLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryVMSourceTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	C.Controller->PlayerState = nullptr;
	const int32 Session = C.Model->BeginView(4, 3);
	TestFalse(TEXT("A late PlayerState starts in loading state"), C.Model->ViewData.bReady);
	C.Controller->PlayerState = C.State;
	C.Model->Advance(0.01f);
	TestTrue(TEXT("PlayerState arrival binds the actual inventory"), C.Model->GetInventory() == C.Inventory && C.Model->ViewData.bReady);
	TestEqual(TEXT("Bag projection includes the real stacks"), C.Model->ViewData.Bag.Items.Num(), 2);
	TestEqual(TEXT("Safe pocket remains a separate projection"), C.Model->ViewData.SafePocket.Items[0].SourceItem.Quantity, 6);
	int32 FullChanges = 0;
	C.Model->OnDataChanged.AddLambda([&](bool ExternalOnly) { if (!ExternalOnly) ++FullChanges; });
	C.Model->SelectItem(C.Seed.Inventory[0].Item, 0);
	TestTrue(TEXT("Selection lives in the model"), C.Model->IsItemSelected(C.Seed.Inventory[0].Item, 0));
	TestEqual(TEXT("Selecting does not rebuild item projections"), FullChanges, 0);
	C.Seed.Inventory[0] = Entry(0, 8);
	TestTrue(TEXT("Replicated replacement is applied"), C.Inventory->ServerApplySnapshot(C.Seed, C.Error));
	TestEqual(TEXT("Replacing the selected item clears its old identity"), C.Model->SelectedSlotIndex, INDEX_NONE);
	C.Model->EndView(Session);
	const int32 ClosedChanges = FullChanges;
	C.Inventory->OnInventoryChanged.Broadcast();
	TestEqual(TEXT("Closed screens no longer subscribe to inventory events"), FullChanges, ClosedChanges);
	TestNull(TEXT("Closing releases the source"), C.Model->GetInventory());
	const int32 Next = C.Model->BeginView(4, 3);
	C.Model->EndView(Session);
	TestTrue(TEXT("An old view cannot close a newer session"), C.Model->IsCurrentSession(Next));
	const int32 Before = FullChanges;
	C.Inventory->OnInventoryChanged.Broadcast();
	TestEqual(TEXT("Reopening binds exactly one inventory listener"), FullChanges, Before + 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryVMRequestsTest, "PADO.UI.Inventory.ViewModel.RequestOrdering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryVMRequestsTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	C.Model->BeginView(4, 3);
	int32 NextId = 100;
	FPDInventoryViewModelTestAccess::SetSender(*C.Model, [&](const FPDInventoryCommand&) { return NextId++; });
	FPDInventoryCommand Command;
	TestTrue(TEXT("Remote-style request is submitted"), FPDInventoryViewModelTestAccess::Submit(*C.Model, Command));
	TestTrue(TEXT("Request waits for the server"), C.Model->bRequestPending);
	TestFalse(TEXT("A second request is blocked"), FPDInventoryViewModelTestAccess::Submit(*C.Model, Command));
	C.Result(999, C.Inventory->GetRevision());
	TestTrue(TEXT("An unrelated completion cannot unlock this request"), C.Model->bRequestPending);
	C.Result(100, C.Inventory->GetRevision() + 1);
	TestTrue(TEXT("An early result waits for its replicated revision"), C.Model->bRequestPending);
	C.Inventory->ServerApplySnapshot(C.Seed, C.Error);
	TestFalse(TEXT("The matching revision unlocks the request"), C.Model->bRequestPending);
	FPDInventoryViewModelTestAccess::Submit(*C.Model, Command);
	C.Inventory->ServerApplySnapshot(C.Seed, C.Error);
	TestTrue(TEXT("Replication alone does not complete a request without its result"), C.Model->bRequestPending);
	C.Result(101, C.Inventory->GetRevision());
	TestFalse(TEXT("A result arriving after replication completes immediately"), C.Model->bRequestPending);
	FPDInventoryViewModelTestAccess::SetSender(*C.Model, [&](const FPDInventoryCommand&)
	{
		C.Result(5000, C.Inventory->GetRevision());
		C.Result(102, C.Inventory->GetRevision() + 1);
		return 102;
	});
	FPDInventoryViewModelTestAccess::Submit(*C.Model, Command);
	TestTrue(TEXT("A synchronous early result also waits for replication"), C.Model->bRequestPending);
	C.Inventory->ServerApplySnapshot(C.Seed, C.Error);
	TestFalse(TEXT("Synchronous result expectation is cleared by replication"), C.Model->bRequestPending);
	FPDInventoryViewModelTestAccess::SetSender(*C.Model, [](const FPDInventoryCommand&) { return 103; });
	FPDInventoryViewModelTestAccess::Submit(*C.Model, Command);
	AddExpectedError(TEXT("Inventory request 103 got no result"), EAutomationExpectedErrorFlags::Contains, 1);
	C.Model->Advance(3.1f);
	TestFalse(TEXT("Missing results release the UI after the configured timeout"), C.Model->bRequestPending);
	FPDInventoryViewModelTestAccess::SetSender(*C.Model, nullptr);
	FPDInventoryDragData Drag;
	Drag.Item = C.Seed.Inventory[0].Item;
	Drag.SourceSlot = 0;
	TestTrue(TEXT("Actual host command is accepted"), C.Model->DropOnInventorySlot(Drag, 2, false));
	TestFalse(TEXT("Actual immediate host completion leaves no pending state"), C.Model->bRequestPending);
	TestTrue(TEXT("Actual host command moves the same item"), C.Inventory->GetContainer().FindBySlot(2) && C.Inventory->GetContainer().FindBySlot(2)->InstanceId == Drag.Item.InstanceId);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryVMQuantityTest, "PADO.UI.Inventory.ViewModel.QuantitySession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryVMQuantityTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	const int32 Session = C.Model->BeginView(4, 3);
	int32 Sent = 0;
	FPDInventoryCommand Captured;
	FPDInventoryViewModelTestAccess::SetSender(*C.Model, [&](const FPDInventoryCommand& Value) { Captured = Value; return ++Sent; });
	C.Model->RequestSplit(C.Seed.Inventory[0].Item, 0);
	const int64 Cancelled = C.Model->QuantityRequest.Id;
	TestEqual(TEXT("Split range comes from the source stack"), C.Model->QuantityRequest.MaxQuantity, 9);
	C.Model->CancelQuantity(Cancelled);
	TestFalse(TEXT("Cancelled prompt cannot send a request"), C.Model->ConfirmQuantity(Cancelled, 3));
	C.Model->RequestSplit(C.Seed.Inventory[0].Item, 0);
	const int64 Confirmed = C.Model->QuantityRequest.Id;
	C.Seed.Inventory[0].Item.Quantity = 8;
	C.Inventory->ServerApplySnapshot(C.Seed, C.Error);
	TestTrue(TEXT("Confirmation sends its prepared request"), C.Model->ConfirmQuantity(Confirmed, 3));
	TestEqual(TEXT("Confirmation retains the original quantity expectation for server stale checking"), Captured.ExpectedSourceQuantity, 10);
	TestEqual(TEXT("Chosen amount is independent of the expected source amount"), Captured.Quantity, 3);
	TestFalse(TEXT("A prompt confirms only once"), C.Model->ConfirmQuantity(Confirmed, 3));
	C.Result(Sent, C.Inventory->GetRevision());
	C.Model->RequestSplit(C.Seed.Inventory[0].Item, 0);
	const int64 Old = C.Model->QuantityRequest.Id;
	C.Model->EndView(Session);
	C.Model->BeginView(4, 3);
	TestFalse(TEXT("A late confirmation from a closed screen is ignored"), C.Model->ConfirmQuantity(Old, 2));
	TestEqual(TEXT("Cancelled/old prompts never mutate or submit"), Sent, 1);
	TestEqual(TEXT("Fake transport never changes actual inventory"), C.Inventory->GetContainer().FindBySlot(0)->Quantity, 8);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryVMStashTest, "PADO.UI.Inventory.ViewModel.StashContext",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryVMStashTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	const int32 Session = C.Model->BeginView(4, 3);
	C.OpenStash();
	TestTrue(TEXT("Main stash state is prepared without a widget"), C.Model->ViewData.bStashOpen && C.Model->ViewData.bShowExternal);
	TestEqual(TEXT("All stash capacity is projected"), C.Model->ViewData.External.SlotCount, C.Inventory->GetStashSlotCapacity());
	TestTrue(TEXT("A stack beyond the old first page is visible without searching"), C.Model->ViewData.External.Items.ContainsByPredicate([](const auto& Row) { return Row.SlotIndex == 83 && Row.DisplayIndex == 83; }));
	int32 ExternalChanges = 0, FullChanges = 0;
	C.Model->OnDataChanged.AddLambda([&](bool ExternalOnly) { if (ExternalOnly) ++ExternalChanges; else ++FullChanges; });
	C.Model->SetStashSearch(FText::FromString(TEXT("Material")));
	TestTrue(TEXT("Search is model state"), C.Model->ViewData.bSearching);
	TestEqual(TEXT("Search preserves the source slot"), C.Model->ViewData.External.Items[0].SlotIndex, 83);
	TestEqual(TEXT("Search packs the result independently"), C.Model->ViewData.External.Items[0].DisplayIndex, 0);
	TestEqual(TEXT("Searching refreshes only external content"), FullChanges, 0);
	C.Model->SetStashSearch(FText::GetEmpty());
	TestEqual(TEXT("Clearing search restores all storage slots"), C.Model->ViewData.External.SlotCount, C.Inventory->GetStashSlotCapacity());
	TestEqual(TEXT("Clearing search restores slot zero"), C.Model->ViewData.External.FirstSlot, 0);
	C.Model->SetStashSearch(FText::FromString(TEXT("Material")));
	C.Model->RequestStashSplit(C.Seed.Stash[0].Item, 83);
	const int64 StashPrompt = C.Model->QuantityRequest.Id;
	FindFProperty<FObjectProperty>(C.Commands->GetClass(), TEXT("OpenedStashAccess"))->SetObjectPropertyValue_InContainer(C.Commands, nullptr);
	C.Commands->OnOpenedContainerChanged.Broadcast();
	TestFalse(TEXT("Closing the stash invalidates its outstanding quantity prompt"), C.Model->ConfirmQuantity(StashPrompt, 2));
	TestTrue(TEXT("Closing the stash clears search state"), C.Model->ViewData.SearchText.IsEmpty());
	C.Model->EndView(Session);
	C.Model->BeginView(4, 3);
	TestTrue(TEXT("A new screen session clears the prior query"), C.Model->ViewData.SearchText.IsEmpty());
	TestFalse(TEXT("A closed stash does not expose search controls"), C.Model->ViewData.bStashOpen);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryVMControllerTest, "PADO.UI.Inventory.ViewModel.ControllerReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryVMControllerTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	C.Model->BeginView(4, 3);
	UPDInventoryCommandComponent* OldCommands = C.Commands;
	APDPlayerController* NewController = C.MakeController();
	NewController->PlayerState = C.State;
	C.Model->HandlePlayerControllerChanged(NewController);
	C.Commands = NewController->GetInventoryCommandComponent();
	FPDInventoryViewModelTestAccess::SetSender(*C.Model, [](const FPDInventoryCommand&) { return 1; });
	FPDInventoryViewModelTestAccess::Submit(*C.Model, FPDInventoryCommand());
	FPDInventoryCommandResult OldResult;
	OldResult.RequestId = 1;
	OldResult.Revision = C.Inventory->GetRevision();
	OldResult.Status = EPDInventoryCommandStatus::Applied;
	OldCommands->OnCommandCompleted.Broadcast(OldResult);
	TestTrue(TEXT("Old controller results cannot complete a new controller request with the same ID"), C.Model->bRequestPending);
	C.Result(1, C.Inventory->GetRevision());
	TestFalse(TEXT("New controller results complete normally"), C.Model->bRequestPending);
	TestTrue(TEXT("World changes retain the new source binding"), C.Model->GetInventory() == C.Inventory);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryVMWidgetTest, "PADO.UI.Inventory.ViewModel.ExistingWBPBindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryVMWidgetTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	// This synchronous widget test needs the game-instance/user index used by CommonUI input routing.
	C.Local->ViewportClient = C.Instance->GetWorldContext()->GameViewport;
	const auto Class = GetDefault<UPDInventoryUISettings>()->InventoryScreenClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Existing inventory screen WBP loads"), Class)) return false;
	auto* Screen = CreateWidget<UPDInventoryScreenWidget>(C.Controller, Class);
	const auto SlateWidget = Screen->TakeWidget();
	Screen->ActivateWidget();
	auto* Model = Screen->GetInventoryViewModel();
	if (!TestNotNull(TEXT("Existing screen has its inventory model"), Model)) return false;
	auto* UI = C.Local->GetSubsystem<UPDUISubsystem>();
	TestTrue(TEXT("The screen uses the local player's shared model"), UI && Model == UI->FindOrCreateViewModel<UPDInventoryViewModel>());
	TestTrue(TEXT("Screen uses the actual replicated source"), Screen->GetInventory() == C.Inventory);
	if (!TestNotNull(TEXT("Existing WBP owns an actual MVVM view"), UMVVMSubsystem::GetViewFromUserWidget(Screen))) return false;
	auto* Status = CastChecked<UTextBlock>(Screen->GetWidgetFromName(TEXT("Text_Status")));
	const auto Font = Status->GetFont();
	const auto Color = Status->GetColorAndOpacity();
	FPDInventoryViewModelTestAccess::ShowStatus(*Model, FText::FromString(TEXT("인벤토리 연결 확인")));
	TestEqual(TEXT("Designer binding receives status changes"), Status->GetText().ToString(), Model->StatusText.ToString());
	TestEqual(TEXT("Designer binding receives status visibility"), Status->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestTrue(TEXT("Binding preserves authored font and color"), Status->GetFont() == Font && Status->GetColorAndOpacity() == Color);
	auto* Grid = Cast<UPDInventorySlotGridWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("BagGrid"))->GetObjectPropertyValue_InContainer(Screen));
	if (!TestNotNull(TEXT("Initialized screen owns the existing bag grid"), Grid)) return false;
	auto* Items = CastChecked<UCanvasPanel>(Grid->GetWidgetFromName(TEXT("Canvas_Items")));
	UPDInventoryItemWidget* Tile = nullptr;
	for (auto* Child : Items->GetAllChildren()) if (auto* Candidate = Cast<UPDInventoryItemWidget>(Child)) { Tile = Candidate; break; }
	if (!TestNotNull(TEXT("Existing item WBP displays prepared inventory"), Tile)) return false;
	Screen->SelectItem(Tile->GetItem(), Tile->GetSlotIndex());
	TestTrue(TEXT("Selection updates the model through the existing screen API"), Model->IsItemSelected(Tile->GetItem(), Tile->GetSlotIndex()));
	TestTrue(TEXT("Selection preserves the pressed tile so dragging can continue"), Items->GetAllChildren().Contains(Tile));
	Model->Advance(4.1f);
	TestEqual(TEXT("Status expiry reaches the WBP binding"), Status->GetVisibility(), ESlateVisibility::Collapsed);
	Screen->DeactivateWidget();
	TestNull(TEXT("Deactivation releases model sources"), Model->GetInventory());
	Screen->ActivateWidget();
	TestTrue(TEXT("Reopening reuses the existing local-player model"), Screen->GetInventoryViewModel() == Model);
	TestEqual(TEXT("Reopening clears selection"), Model->SelectedSlotIndex, INDEX_NONE);
	Screen->DeactivateWidget();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryTacticalSurfaceTest, "PADO.UI.Inventory.TacticalSurface",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryTacticalSurfaceTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	const TArray<FString> Paths = {
		TEXT("/Game/PADO/Item/Definition/DA_Item_AssaultRifle"), TEXT("/Game/PADO/Item/Definition/DA_Item_Pistol"),
		TEXT("/Game/PADO/Item/Definition/Equipment/DA_Item_Helmet_Basic"), TEXT("/Game/PADO/Item/Definition/Equipment/DA_Item_Vest_Basic"),
		TEXT("/Game/PADO/Item/Definition/Equipment/DA_Item_Backpack_Basic"), TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Heal"),
		TEXT("/Game/PADO/Item/Definition/Ammo/DA_Item_Ammo_Rifle_Basic"), TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Grenade")};
	TArray<UPDItemDefinition*> Definitions;
	for (const auto& Path : Paths)
	{
		auto* Definition = LoadObject<UPDItemDefinition>(nullptr, *Path);
		if (!TestNotNull(TEXT("Real item definition loads"), Definition)) return false;
		Definitions.Add(Definition);
	}
	auto* Catalog = UPDItemCatalogSubsystem::GetCatalog(C.Instance);
	if (!TestNotNull(TEXT("Visual fixture uses the complete game catalog"), Catalog)) return false;
	C.Inventory->SetCatalogOverride(Catalog);
	auto MakeEntry = [&Definitions](int32 Definition, int32 Slot, int32 Quantity = 1)
	{
		FPDItemContainerEntry E;
		E.SlotIndex = Slot; E.Item = FPDItemInstance::MakeNew(Definitions[Definition]->ItemId, Quantity);
		return E;
	};
	FPDPersonalItemSnapshot Seed;
	for (int32 Slot = 0; Slot < 5; ++Slot) Seed.Equipment.Add(MakeEntry(Slot, Slot));
	Seed.Inventory = {MakeEntry(5, 0, 3), MakeEntry(6, C.Inventory->GetBaseSlotCapacity(), 30)};
	Seed.SafePocket = {MakeEntry(5, 0, 1)};
	Seed.Stash = {MakeEntry(5, 0, 2), MakeEntry(6, 1, 60), MakeEntry(7, 83, 1), MakeEntry(5, 199, 1)};
	if (!TestTrue(TEXT("Real inventory fixture accepts the snapshot"), C.Inventory->ServerApplySnapshot(Seed, C.Error))) { AddError(C.Error); return false; }
	C.Local->ViewportClient = C.Instance->GetWorldContext()->GameViewport;
	auto* Screen = CreateWidget<UPDInventoryScreenWidget>(C.Controller, GetDefault<UPDInventoryUISettings>()->InventoryScreenClass.LoadSynchronous());
	const auto Slate = Screen->TakeWidget(); Screen->ActivateWidget(); C.OpenStash();
	auto* Model = Screen->GetInventoryViewModel();
	TestEqual(TEXT("Base section uses real base capacity"), Model->ViewData.Bag.SlotCount, C.Inventory->GetBaseSlotCapacity());
	TestEqual(TEXT("Backpack starts at the real next slot"), Model->ViewData.Backpack.FirstSlot, C.Inventory->GetBaseSlotCapacity());
	TestEqual(TEXT("Backpack is a separate section"), Model->ViewData.Backpack.SlotCount, C.Inventory->GetBackpackSlotCapacity());
	TestTrue(TEXT("Final stash slot is reachable without page selection"), Model->ViewData.External.Items.ContainsByPredicate([](const auto& Row) { return Row.SlotIndex == 199; }));
	auto Object = [Screen](const TCHAR* Name) { return FindFProperty<FObjectProperty>(Screen->GetClass(), Name)->GetObjectPropertyValue_InContainer(Screen); };
	auto* Grid = CastChecked<UPDInventorySlotGridWidget>(Object(TEXT("BagGrid")));
	auto* Tile = CastChecked<UPDInventoryItemWidget>(CastChecked<UCanvasPanel>(Grid->GetWidgetFromName(TEXT("Canvas_Items")))->GetChildAt(1));
	// Canvas_Items retains the authored preview image at index zero.
	if (TestNotNull(TEXT("Occupied tile has category metadata"), Tile->GetWidgetFromName(TEXT("Text_Category"))))
	{
		TestFalse(TEXT("Name is shown even when an icon exists"), CastChecked<UTextBlock>(Tile->GetWidgetFromName(TEXT("Text_Label")))->GetText().IsEmpty());
		TestFalse(TEXT("Actual item category is displayed"), CastChecked<UTextBlock>(Tile->GetWidgetFromName(TEXT("Text_Category")))->GetText().IsEmpty());
	}
	auto* CategoryIcon = Cast<UImage>(Tile->GetWidgetFromName(TEXT("Image_Category")));
	if (!TestNotNull(TEXT("Item classification is a real pictogram"), CategoryIcon)) return false;
	TestNotNull(TEXT("The presentation resolves the category texture"), CategoryIcon->GetBrush().GetResourceObject());
	TestEqual(TEXT("Healing items use their actual heal tag"), PDItemPresentation::GetCategoryIconKey(Definitions[5]), FName(TEXT("Medical")));
	TestEqual(TEXT("Ammo uses its actual ammo trait"), PDItemPresentation::GetCategoryIconKey(Definitions[6]), FName(TEXT("Ammo")));
	Screen->SelectItem(Tile->GetItem(), Tile->GetSlotIndex());
	TestNull(TEXT("The inventory has no retired item information overlay"), Screen->GetWidgetFromName(TEXT("InventoryDockOverlay")));
	auto* Controls = CastChecked<UPDStashPageTabsWidget>(Object(TEXT("StashTabs")));
	auto* Scroll = Cast<UScrollBox>(Controls->GetWidgetFromName(TEXT("StashContinuousScroll")));
	TestNotNull(TEXT("Stash grid has its own continuous scroll"), Scroll);
	TestTrue(TEXT("Search remains outside the scrolling grid"), Controls->GetWidgetFromName(TEXT("SearchRow"))->GetParent() != Scroll);
	auto* Hover = CreateWidget<UPDItemTooltipWidget>(C.Controller, PDInventoryUI::GetPresentation(Screen).TooltipClass.LoadSynchronous());
	if (!TestNotNull(TEXT("Approved hover card loads"), Hover)) return false;
	const auto HoverSlate = Hover->TakeWidget();
	const FPDItemInstance HealItem = Seed.Inventory[0].Item;
	Hover->Configure(HealItem);
	auto HoverText = [Hover](const TCHAR* Name) { return CastChecked<UTextBlock>(Hover->GetWidgetFromName(Name))->GetText(); };
	const auto InitialInfo = PDItemPresentation::MakeTooltip(Hover, HealItem, INDEX_NONE, C.Local);
	TestEqual(TEXT("Hover has real healing effect"), InitialInfo.HealAmount.ToString(), FString(TEXT("+40")));
	TestEqual(TEXT("Hover has actual use duration"), InitialInfo.UseTime.ToString(), FString(TEXT("3초")));
	TestEqual(TEXT("Hover separates quantity and stack capacity"), HoverText(TEXT("Text_QuantityValue")).ToString(), FString(TEXT("3 / 5")));
	TestEqual(TEXT("Hover displays the stack total weight"), HoverText(TEXT("Text_WeightValue")).ToString(), FString(TEXT("1.5 kg")));
	auto* User = C.State->GetAbilitySystemComponent();
	User->SetNumericAttributeBase(UPDCombatAttributeSet::GetHealAmountBonusAttribute(), 10.f);
	User->SetNumericAttributeBase(UPDCombatAttributeSet::GetHealTimeReductionAttribute(), .5f);
	Hover->Configure(HealItem);
	TestEqual(TEXT("Hover uses the same research heal bonus as gameplay"), HoverText(TEXT("Text_HealValue")).ToString(), FString(TEXT("+50")));
	TestEqual(TEXT("Hover uses the same research time reduction as gameplay"), HoverText(TEXT("Text_UseTimeValue")).ToString(), FString(TEXT("2.5초")));
	User->SetNumericAttributeBase(UPDCombatAttributeSet::GetHealAmountBonusAttribute(), 0.f);
	User->SetNumericAttributeBase(UPDCombatAttributeSet::GetHealTimeReductionAttribute(), 0.f);
	Hover->Configure(Seed.Equipment[0].Item);
	TestEqual(TEXT("Switching to a weapon clears healing rows"), Hover->GetWidgetFromName(TEXT("TooltipHealRow"))->GetVisibility(), ESlateVisibility::Collapsed);
	Hover->Configure(Seed.Inventory[1].Item);
	TestEqual(TEXT("Ammo has no invented effect block"), Hover->GetWidgetFromName(TEXT("TooltipEffects"))->GetVisibility(), ESlateVisibility::Collapsed);
	Hover->Configure(HealItem, INDEX_NONE, false);
	TestEqual(TEXT("Native shop tooltip can hide the inventory context hint"), Hover->GetWidgetFromName(TEXT("TooltipHint"))->GetVisibility(), ESlateVisibility::Collapsed);
	Hover->Configure(HealItem);
	for (const FVector2D Cursor : {FVector2D(0,0), FVector2D(1020,0), FVector2D(0,765), FVector2D(1020,765)})
	{
		const FVector2D Position = UPDItemTooltipWidget::CalculatePosition(Cursor, FVector2D(360,350), FVector2D(1024,768));
		TestTrue(TEXT("Hover remains inside every viewport edge"), Position.X >= 8 && Position.Y >= 8 && Position.X + 360 <= 1016 && Position.Y + 350 <= 760);
	}
	if (FApp::CanEverRender())
	{
		FAssetCompilingManager::Get().FinishAllCompilation();
		FWidgetRenderer Renderer(false);
		const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/InventoryA");
		IFileManager::Get().MakeDirectory(*Directory, true);
		auto SaveRender = [this, &Renderer, &Directory](const TSharedRef<SWidget>& Root, const FVector2D DrawSize, const TCHAR* Prefix)
		{
			Renderer.DrawWidget(Root, DrawSize); Renderer.DrawWidget(Root, DrawSize);
			if (auto* Target = Renderer.DrawWidget(Root, DrawSize))
			{
				TArray64<uint8> Bytes;
				FImage Image;
				if (FImageUtils::GetRenderTargetImage(Target, Image))
				{
					if (Image.Format == ERawImageFormat::BGRA8)
					{
						for (FColor& Pixel : Image.AsBGRA8())
							Pixel = FLinearColor(Pixel.R / 255.f, Pixel.G / 255.f, Pixel.B / 255.f, Pixel.A / 255.f).ToFColorSRGB();
						Image.GammaSpace = EGammaSpace::sRGB;
					}
					FImageUtils::CompressImage(Bytes, TEXT("PNG"), Image);
					TestTrue(TEXT("Actual inventory render saved"), FFileHelper::SaveArrayToFile(Bytes, *(Directory / FString::Printf(TEXT("%s_%dx%d.png"), Prefix, int32(DrawSize.X), int32(DrawSize.Y)))));
				}
			}
		};
		for (const FVector2D DrawSize : {FVector2D(1920,1080), FVector2D(1280,720), FVector2D(1024,768), FVector2D(1920,1200), FVector2D(2560,1080)})
		{
			SaveRender(Slate, DrawSize, TEXT("Inventory"));
			Hover->ForceLayoutPrepass();
			const FVector2D Cursor = Tile->GetCachedGeometry().LocalToAbsolute(FVector2D(76,76));
			const FVector2D Position = UPDItemTooltipWidget::CalculatePosition(Cursor, Hover->GetDesiredSize(), DrawSize);
			const TSharedRef<SWidget> Composite = SNew(SOverlay)
				+ SOverlay::Slot()[Slate]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(Position.X,Position.Y,0,0))[HoverSlate];
			SaveRender(Composite, DrawSize, TEXT("InventoryHover"));
			if (DrawSize == FVector2D(1280,720))
			{
				const int32 Revision = C.Inventory->GetRevision();
				auto* Drag = Screen->BeginDrag(Seed.Inventory[0].Item, 0, false);
				if (!TestNotNull(TEXT("Existing drag creates its usual operation"), Drag)) return false;
				TestTrue(TEXT("Drag visual stays translucent without blocking the target"), Drag->DefaultDragVisual->GetRenderOpacity() > 0.f && Drag->DefaultDragVisual->GetRenderOpacity() < 1.f);
				const FVector2D Point = Grid->GetCachedGeometry().LocalToAbsolute(FVector2D(Screen->GetCellSize()+20,20));
				auto NativeDrag = FUMGDragDropOp::New(Drag,0,Point,Tile->GetCachedGeometry().GetAbsolutePosition(),1.f,StaticCastSharedRef<SObjectWidget>(Tile->TakeWidget()));
				const FPointerEvent Pointer(0,Point,Point,TSet<FKey>{EKeys::LeftMouseButton},EKeys::LeftMouseButton,0.f,FModifierKeysState());
				const FDragDropEvent Event(Pointer,NativeDrag);
				auto GridSlate = Grid->TakeWidget();
				auto* Preview = CastChecked<UImage>(Grid->GetWidgetFromName(TEXT("Image_Preview")));
				GridSlate->OnDragOver(Grid->GetCachedGeometry(),Event);
				auto* Material = Preview->GetDynamicMaterial();
				if (!TestNotNull(TEXT("Existing preview uses the authored effect material"), Material)) return false;
				TestEqual(TEXT("A valid existing move selects the allowed appearance"), Material->K2_GetScalarParameterValue(TEXT("Invalid")),0.f);
				SaveRender(Slate,DrawSize,TEXT("InventoryDropAllowed"));
				auto* Equipment = CastChecked<UUserWidget>(Screen->GetWidgetFromName(TEXT("Widget_EquipmentPanel")));
				auto* Weapon = CastChecked<UUserWidget>(Equipment->GetWidgetFromName(TEXT("Slot_PrimaryWeapon")));
				auto* WeaponDrag = Screen->BeginDrag(Seed.Equipment[0].Item,0,true);
				const FVector2D BlockedPoint = Grid->GetCachedGeometry().LocalToAbsolute(FVector2D(20,20));
				auto NativeWeaponDrag = FUMGDragDropOp::New(WeaponDrag,0,BlockedPoint,Weapon->GetCachedGeometry().GetAbsolutePosition(),1.f,StaticCastSharedRef<SObjectWidget>(Weapon->TakeWidget()));
				const FDragDropEvent BlockedEvent(FPointerEvent(0,BlockedPoint,BlockedPoint,TSet<FKey>{EKeys::LeftMouseButton},EKeys::LeftMouseButton,0.f,FModifierKeysState()),NativeWeaponDrag);
				GridSlate->OnDragOver(Grid->GetCachedGeometry(),BlockedEvent);
				TestEqual(TEXT("Existing incompatible equipment swap selects the blocked appearance"), Material->K2_GetScalarParameterValue(TEXT("Invalid")),1.f);
				SaveRender(Slate,DrawSize,TEXT("InventoryDropBlocked"));
				GridSlate->OnDragLeave(Event);
				TestEqual(TEXT("Leaving the grid clears its existing preview"), Preview->GetVisibility(),ESlateVisibility::Collapsed);
				auto* Head = CastChecked<UUserWidget>(Equipment->GetWidgetFromName(TEXT("Slot_Headwear")));
				auto HeadSlate = Head->TakeWidget();
				HeadSlate->OnDragEnter(Head->GetCachedGeometry(),Event);
				auto* HeadPreview = CastChecked<UImage>(Head->GetWidgetFromName(TEXT("Image_Preview")));
				TestEqual(TEXT("A non-equipment item uses the existing equipment rejection"), HeadPreview->GetDynamicMaterial()->K2_GetScalarParameterValue(TEXT("Invalid")),1.f);
				HeadSlate->OnDragLeave(Event);
				TestEqual(TEXT("Leaving equipment clears the effect"),HeadPreview->GetVisibility(),ESlateVisibility::Collapsed);
				TestEqual(TEXT("Drag appearance never changes inventory data"),C.Inventory->GetRevision(),Revision);
			}
		}
	}
	Tile->SetContainerState(true, false, false);
	TestEqual(TEXT("Unknown loot does not leak its category"), Tile->GetWidgetFromName(TEXT("Text_Category"))->GetVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("Unknown loot also hides the category pictogram"), CategoryIcon->GetVisibility(), ESlateVisibility::Collapsed);
	Screen->DeactivateWidget();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInteractionDetailsTest, "PADO.UI.Inventory.InteractionDetails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInteractionDetailsTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	auto* Definition = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Heal"));
	if (!TestNotNull(TEXT("Real item loads for the detail preview"), Definition)) return false;
	C.Inventory->SetCatalogOverride(UPDItemCatalogSubsystem::GetCatalog(C.Instance));
	const auto Item = FPDItemInstance::MakeNew(Definition->ItemId, 3);
	auto* Tile = CreateWidget<UPDInventoryItemWidget>(C.Controller, GetDefault<UPDInventoryUISettings>()->MainPresentation.LoadSynchronous()->ItemClass.LoadSynchronous());
	const auto TileSlate = Tile->TakeWidget();
	Tile->Setup(nullptr, Item, 0, 96.f, false);
	auto* FX = Cast<UImage>(Tile->GetWidgetFromName(TEXT("FX_Interaction")));
	if (!TestNotNull(TEXT("The authored interaction layer exists"), FX)) return false;
	const auto RestingTileBrush=CastChecked<UBorder>(Tile->GetWidgetFromName(TEXT("Border_Background")))->Background;
	Tile->SetPreviewHovered(true);
	TestTrue(TEXT("Hover leaves the resting stroke unchanged"), CastChecked<UBorder>(Tile->GetWidgetFromName(TEXT("Border_Background")))->Background == RestingTileBrush);
	Tile->AccentMotion.Advance(*Tile, .05f);
	TestEqual(TEXT("Hover leaves the effect idle"), Tile->AccentMotion.Level, 0.f);
	Tile->SetSelected(true);
	Tile->AccentMotion.Advance(*Tile, .08f);
	TestTrue(TEXT("Selection still fades in"), Tile->AccentMotion.Level > 0.f && Tile->AccentMotion.Level < 1.f);
	TestEqual(TEXT("The effect cannot intercept pointer input"), FX->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestNotNull(TEXT("The effect owns a per-tile dynamic material"), FX->GetDynamicMaterial());
	const float BeforeRefresh = Tile->AccentMotion.Elapsed;
	Tile->SetSelected(true);
	TestEqual(TEXT("Refreshing the same selection does not restart the sweep"), Tile->AccentMotion.Elapsed, BeforeRefresh);
	Tile->SetPreviewHovered(false);
	Tile->SetSelected(false);
	Tile->AccentMotion.Advance(*Tile, .5f);
	TestEqual(TEXT("Leaving a tile clears the accent after settling"), FX->GetVisibility(), ESlateVisibility::Collapsed);
	Tile->SetPreviewHovered(true);
	Tile->AccentMotion.Advance(*Tile, .08f);
	Tile->SetContainerState(true, false, false);
	TestEqual(TEXT("Unrevealed loot clears any previous accent"), FX->GetVisibility(), ESlateVisibility::Collapsed);
	Tile->Setup(nullptr, Item, 0, 96.f, false);
	Tile->SetPreviewHovered(false);
	Tile->AccentMotion.Reset(*Tile);
	TestEqual(TEXT("Effects preserve the square layout"), Tile->SizeBox_Root->GetWidthOverride(), 96.f);
	if (FApp::CanEverRender())
	{
		auto* Hover = CreateWidget<UPDItemTooltipWidget>(C.Controller, PDInventoryUI::GetPresentation(Tile).TooltipClass.LoadSynchronous());
		const auto HoverSlate = Hover->TakeWidget();
		Hover->Configure(Item);
		Hover->SetVisibility(ESlateVisibility::Collapsed);
		const TSharedRef<SWidget> Composite = SNew(SOverlay)
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(20,130,0,0))[TileSlate]
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(144,16,0,0))[HoverSlate];
		FAssetCompilingManager::Get().FinishAllCompilation();
		for (int32 Frame = 0; Frame <= 41; ++Frame)
		{
			if (Frame == 1) { Tile->SetPreviewHovered(true); Hover->SetVisibility(ESlateVisibility::HitTestInvisible); Hover->BeginEntrance(); }
			if (Frame == 17) Tile->SetSelected(true);
			if (Frame == 33) { Tile->SetPreviewHovered(false); Hover->SetVisibility(ESlateVisibility::Collapsed); }
			if (Frame == 34) Tile->SetSelected(false);
			Tile->AccentMotion.Advance(*Tile, Frame == 0 ? 0.f : .02f);
			TestTrue(TEXT("Actual interaction frame saves"),PDInventoryControlsTests::Capture(Composite,*FString::Printf(TEXT("Frame_%02d.png"),Frame),FVector2D(540,420),.02f));
		}
		auto* Menu = CreateWidget<UPDItemActionMenuWidget>(C.Controller, PDInventoryUI::GetPresentation(Tile).ActionMenuClass.LoadSynchronous());
		const auto MenuSlate=Menu->TakeWidget();
		Menu->Configure(nullptr,Item,0,false,false,INDEX_NONE,FVector2D(144,16));
		const TSharedRef<SWidget> ContextState=SNew(SOverlay)
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(20,130,0,0))[TileSlate]
			+ SOverlay::Slot()[MenuSlate];
		auto* Drop=CastChecked<UButton>(Menu->GetWidgetFromName(TEXT("Button_Drop")));
		const auto MenuBrush=CastChecked<UBorder>(Menu->GetWidgetFromName(TEXT("Panel_Menu")))->Background;
		FVector2D RestingMenuSize=FVector2D::ZeroVector;
		for (const bool Hovered : {false,true})
		{
			if (Hovered) Drop->TakeWidget()->OnMouseEnter(Drop->GetCachedGeometry(),FPointerEvent());
			TestTrue(TEXT("Actual context state saves"),PDInventoryControlsTests::Capture(ContextState,Hovered ? TEXT("Context-Hover.png") : TEXT("Context-Resting.png"),FVector2D(540,420),0.f));
			const auto Size=Menu->GetWidgetFromName(TEXT("Panel_Menu"))->GetDesiredSize();
			if(!Hovered)RestingMenuSize=Size;
			else TestTrue(TEXT("Hover cannot change the menu panel size"),Size.Equals(RestingMenuSize,.1f));
		}
		const float ActionHeight=Drop->GetCachedGeometry().GetLocalSize().Y;
		for(const FName Name:{FName(TEXT("Button_Use")),FName(TEXT("Button_Split")),FName(TEXT("Button_Quickslot"))})
			if(const auto* Action=Menu->GetWidgetFromName(Name);Action && Action->IsVisible())
				TestTrue(TEXT("Visible context actions share one authored row height"),FMath::IsNearlyEqual(Action->GetCachedGeometry().GetLocalSize().Y,ActionHeight,.1f));
		Drop->TakeWidget()->OnMouseLeave(FPointerEvent());
		Menu->ConfigureForStash(nullptr,Item,0,FVector2D(144,16));
		TestTrue(TEXT("Context reuse preserves its authored panel contour"),CastChecked<UBorder>(Menu->GetWidgetFromName(TEXT("Panel_Menu")))->Background==MenuBrush);
	}
	Tile->AccentMotion.Reset(*Tile);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLootPresentationTest, "PADO.UI.Inventory.LootDiscovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDLootPresentationTest::RunTest(const FString&)
{
    using namespace PDInventoryViewModelTests;
    FContext C;
    auto* Catalog = UPDItemCatalogSubsystem::GetCatalog(C.Instance);
    C.Inventory->SetCatalogOverride(Catalog);
    auto* Owner = C.Instance->GetWorld()->SpawnActor<AActor>();
    auto* Container = NewObject<UPDLootContainerComponent>(Owner);
    Container->SetRollLootAtBeginPlay(false); Container->RegisterComponent(); Container->SetCatalogOverride(Catalog);
    const auto Known = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Basic"));
    const auto Heal = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal"));
    auto* GrenadeDef = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Grenade"));
    if (!TestNotNull(TEXT("Real grenade definition loads"), GrenadeDef)) return false;
    const auto Grenade = GrenadeDef->ItemId;
    Container->ServerCreateItem(Known, 30); Container->ServerCreateItem(Heal, 2); Container->ServerCreateItem(Grenade, 1);
    Container->ServerRevealItemKindFor(C.State, Known); Container->ServerBeginViewing(C.State);
    auto* Opened = FindFProperty<FObjectProperty>(C.Commands->GetClass(), TEXT("OpenedContainer"));
    Opened->SetObjectPropertyValue_InContainer(C.Commands, Container);
    C.Local->ViewportClient = C.Instance->GetWorldContext()->GameViewport;
    auto* Screen = CreateWidget<UPDInventoryScreenWidget>(C.Controller, GetDefault<UPDInventoryUISettings>()->InventoryScreenClass.LoadSynchronous());
    const auto Slate = Screen->TakeWidget(); Screen->ActivateWidget();
    auto* Model = Screen->GetInventoryViewModel();
    auto* Grid = CastChecked<UPDInventorySlotGridWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("ExternalGrid"))->GetObjectPropertyValue_InContainer(Screen));
    auto FindTile = [Grid](const FGameplayTag Id) -> UPDInventoryItemWidget*
    {
        const auto* Found = Grid->ItemWidgets.FindByPredicate([Id](const auto& W) { return W->GetItem().ItemId == Id; });
        return Found ? Found->Get() : nullptr;
    };
    auto* Searching = FindTile(Heal);
    if (!TestNotNull(TEXT("Existing container data reaches the screen"), Searching)) return false;
    const FGuid Id = Searching->GetItem().InstanceId;
    TestEqual(TEXT("Opening known loot does not queue discovery"), Grid->DiscoveryStarts.Num(), 0);
    TestNotNull(TEXT("Search is a slot-local sweep image"), Cast<UImage>(Searching->GetWidgetFromName(TEXT("Panel_Searching"))));
    TestNull(TEXT("Inventory has no duplicate journal entry"), Screen->GetWidgetFromName(TEXT("Button_Journal")));
    TestNull(TEXT("Container has no added search progress bar"), Screen->GetWidgetFromName(TEXT("LootSearchProgress")));
    TestEqual(TEXT("Existing revealing flag drives the slot-local search"), Searching->GetWidgetFromName(TEXT("Panel_Searching"))->GetVisibility(), ESlateVisibility::HitTestInvisible);
    TestEqual(TEXT("Search hides the actual item icon"), Searching->Image_Icon->GetVisibility(), ESlateVisibility::Collapsed);
    TestEqual(TEXT("Search hides actual quantity"), Searching->Text_Count->GetVisibility(), ESlateVisibility::Collapsed);
    TestTrue(TEXT("Search animation has a running timer"), Searching->LootMotionTimer.IsValid());
	const auto SearchTimer = Searching->LootMotionTimer.Pin();
	Model->Refresh(true);
	TestTrue(TEXT("An unchanged search retains its tile and timer"), FindTile(Heal) == Searching && Searching->LootMotionTimer.Pin() == SearchTimer);
    TestTrue(TEXT("Waiting loot stays blank until searched"), CastChecked<UTextBlock>(FindTile(Grenade)->GetWidgetFromName(TEXT("Text_Unidentified")))->GetText().IsEmpty());
    int32 Notifications = 0;
    Model->OnContainerItemRevealed.AddLambda([&Notifications](const auto&, bool) { ++Notifications; });
    Container->ServerRevealItemKindFor(C.State, Heal);
    TestEqual(TEXT("The existing reveal notification fires once"), Notifications, 1);
    if (!TestTrue(TEXT("Screen queues discovery from the existing notification"), Grid->DiscoveryStarts.Contains(Id))) return false;
    const double OriginalStart = Grid->DiscoveryStarts[Id] = FPlatformTime::Seconds() - .2;
    Model->Refresh(true);
    auto* Revealed = FindTile(Heal);
	TestTrue(TEXT("Revealing updates the same unknown tile"), Revealed == Searching);
    TestEqual(TEXT("A grid refresh resumes the original animation time"), Revealed->DiscoveryStartedAt, OriginalStart);
    TestEqual(TEXT("Existing ViewModel deduplicates reveal notifications"), Notifications, 1);
    TestEqual(TEXT("Completion removes the search sweep"), Revealed->GetWidgetFromName(TEXT("Panel_Searching"))->GetVisibility(), ESlateVisibility::Collapsed);
    TestEqual(TEXT("Discovery cannot intercept pointer input"), Revealed->GetWidgetFromName(TEXT("FX_Discovery"))->GetVisibility(), ESlateVisibility::HitTestInvisible);
    Revealed->SetPreviewHovered(true); Revealed->SetPreviewHovered(false);
    TestEqual(TEXT("Hover does not cancel discovery"), Revealed->DiscoveryStartedAt, OriginalStart);
    Revealed->UpdateLootVisuals(OriginalStart + Revealed->DiscoverySeconds + .1);
    TestEqual(TEXT("Discovery finishes instead of looping"), Revealed->GetWidgetFromName(TEXT("FX_Discovery"))->GetVisibility(), ESlateVisibility::Collapsed);
    Grid->DiscoveryStarts[Id] = FPlatformTime::Seconds() - 3.; Model->Refresh(true);
    TestTrue(TEXT("Expired effects do not restart during refresh"), FindTile(Heal)->DiscoveryStartedAt < 0.);
    auto WithoutItem = Model->ViewData.External;
    WithoutItem.Items.RemoveAll([Id](const auto& Row) { return Row.SourceItem.InstanceId == Id; });
    Grid->RefreshViewData(WithoutItem, 104.f);
    TestFalse(TEXT("Removed items are removed from animation timing"), Grid->DiscoveryStarts.Contains(Id));
    Opened->SetObjectPropertyValue_InContainer(C.Commands, nullptr); C.Commands->OnOpenedContainerChanged.Broadcast();
    Opened->SetObjectPropertyValue_InContainer(C.Commands, Container); C.Commands->OnOpenedContainerChanged.Broadcast();
    TestEqual(TEXT("Reopening known loot does not replay effects"), Grid->DiscoveryStarts.Num(), 0);
    TestEqual(TEXT("Reopening does not emit an extra reveal notification"), Notifications, 1);
	// Click twice on the same tile without a mouse-leave event.
	auto* QuickMoveTile = FindTile(Known);
	if (!TestNotNull(TEXT("Known loot is available for stationary-pointer quick move"), QuickMoveTile)) return false;
	const FPDItemInstance MovingItem = QuickMoveTile->GetItem();
	Screen->ShowTooltip(MovingItem, EPDInventoryLocation::LootContainer);
	auto* TooltipProperty = FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("Tooltip"));
	auto* ActiveTooltip = Cast<UPDItemTooltipWidget>(TooltipProperty->GetObjectPropertyValue_InContainer(Screen));
	if (!TestNotNull(TEXT("Hover card exists before moving"), ActiveTooltip)) return false;
	TestEqual(TEXT("Hover card is visible before moving"), ActiveTooltip->GetVisibility(), ESlateVisibility::HitTestInvisible);
	const FPointerEvent DoubleClick(0, FVector2D::ZeroVector, FVector2D::ZeroVector,
		TSet<FKey>(), EKeys::LeftMouseButton, 0.f, FModifierKeysState());
	const FGeometry ItemGeometry = FGeometry::MakeRoot(FVector2D(80, 80), FSlateLayoutTransform());
	const auto QuickMoveSlate = QuickMoveTile->TakeWidget();
	QuickMoveSlate->OnMouseButtonDown(ItemGeometry, DoubleClick);
	TestTrue(TEXT("The real double-click handler consumes quick move"), QuickMoveSlate->OnMouseButtonDoubleClick(ItemGeometry, DoubleClick).IsEventHandled());
	QuickMoveSlate->OnMouseButtonUp(ItemGeometry, DoubleClick);
	TestEqual(TEXT("Quick move clears the tooltip without mouse leave"), ActiveTooltip->GetVisibility(), ESlateVisibility::Collapsed);
    Model->OnContainerItemRevealed.Clear(); Screen->DeactivateWidget();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryCommonActionsTest, "PADO.UI.Inventory.CommonActions.AllSurfaces",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
struct FInventoryPresentationNativeAccess : UPDInventoryScreenWidget { using UPDInventoryScreenWidget::NativeTick; };
bool FPDInventoryCommonActionsTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	auto* Catalog = UPDItemCatalogSubsystem::GetCatalog(C.Instance);
	auto* Weapon = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/DA_Item_AssaultRifle"));
	auto* Heal = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Heal"));
	if (!TestNotNull(TEXT("Actual catalog"), Catalog) || !TestNotNull(TEXT("Actual weapon"), Weapon)
		|| !TestNotNull(TEXT("Actual consumable"), Heal)) return false;
	C.Inventory->SetCatalogOverride(Catalog);
	FPDPersonalItemSnapshot Empty;
	if (!TestTrue(TEXT("Old test seed cleared"), C.Inventory->ServerApplySnapshot(Empty, C.Error))) return false;
	C.Local->ViewportClient = C.Instance->GetWorldContext()->GameViewport;
	auto* Viewport = C.Local->ViewportClient.Get();
	const auto ViewportWidget = SNew(SViewport);
	TSharedPtr<FSceneViewport> Scene = Viewport->CreateViewport(ViewportWidget);
	Viewport->Viewport = Scene.Get();
	Scene->SetInitialSize(FIntPoint(1280, 720));
	const auto Layers = SNew(SGameLayerManager).SceneViewport(Scene.Get());
	Viewport->SetGameLayerManager(Layers);
	ON_SCOPE_EXIT { Viewport->SetGameLayerManager(nullptr); Viewport->Viewport = nullptr; Scene.Reset(); };
	auto* Screen = CreateWidget<UPDInventoryScreenWidget>(C.Controller, GetDefault<UPDInventoryUISettings>()->InventoryScreenClass.LoadSynchronous());
	const auto ScreenSlate = Screen->TakeWidget();
	Screen->AddToPlayerScreen();
	Screen->ActivateWidget();
	auto* Model = Screen->GetInventoryViewModel();
	ON_SCOPE_EXIT { FPDInventoryViewModelTestAccess::SetSender(*Model, nullptr); Screen->DeactivateWidget(); Screen->RemoveFromParent(); };
	// Existing quantity-dialog tests cover its rendering; exercise the menu's real confirmation continuation here.
	Model->OnQuantityRequested.RemoveAll(Screen);
	UPDLootContainerComponent* ActiveLoot = nullptr;
	int32 Requests = 0;
	bool bDelayReply = false;
	FPDInventoryCommand Last;
	FPDInventoryViewModelTestAccess::SetSender(*Model, [&](const FPDInventoryCommand& Command)
	{
		Last = Command;
		const int32 Id = ++Requests;
		if (bDelayReply) return Id;
		auto Result = UPDInventoryComponent::IsContainerCommand(Command.Type)
			? C.Inventory->ServerExecuteContainerCommand(Command, *ActiveLoot)
			: UPDInventoryComponent::IsStashCommand(Command.Type) ? C.Inventory->ServerExecuteStashCommand(Command)
			: C.Inventory->ServerExecuteCommand(Command);
		Result.RequestId = Id;
		C.Commands->OnCommandCompleted.Broadcast(Result);
		return Id;
	});
	const auto Grid = [Screen](const TCHAR* Name)
	{
		return CastChecked<UPDInventorySlotGridWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), Name)->GetObjectPropertyValue_InContainer(Screen));
	};
	const auto FindTile = [](UPDInventorySlotGridWidget* Source, const FGuid& Id) -> UPDInventoryItemWidget*
	{
		auto* Canvas = CastChecked<UCanvasPanel>(Source->GetWidgetFromName(TEXT("Canvas_Items")));
		for (auto* Child : Canvas->GetAllChildren())
			if (auto* Tile = Cast<UPDInventoryItemWidget>(Child); Tile && Tile->GetItem().InstanceId == Id) return Tile;
		return nullptr;
	};
	const auto Menu = [Screen]()
	{
		return Cast<UPDItemActionMenuWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("ItemMenu"))->GetObjectPropertyValue_InContainer(Screen));
	};
	const auto Button = [&](const TCHAR* Name) { return CastChecked<UButton>(Menu()->GetWidgetFromName(Name)); };
	const FPointerEvent RightClick(0, FVector2D::ZeroVector, FVector2D::ZeroVector,
		TSet<FKey>(), EKeys::RightMouseButton, 0.f, FModifierKeysState());
	const FVector2D Inside(10, 10);
	const FGeometry ItemGeometry = FGeometry::MakeRoot(FVector2D(80, 80), FSlateLayoutTransform());
	const FPointerEvent ShiftClick(0, Inside, Inside, TSet<FKey>(), EKeys::LeftMouseButton, 0.f,
		FModifierKeysState(true, false, false, false, false, false, false, false, false));
	const auto CheckTooltip = [&](const TSharedRef<SWidget>& Slate, const FPDItemInstance& Item, const EPDInventoryLocation Location)
	{
		Slate->OnMouseEnter(FGeometry(), RightClick);
		auto* Info = Cast<UPDItemTooltipWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("Tooltip"))->GetObjectPropertyValue_InContainer(Screen));
		if (!TestNotNull(TEXT("Actual source hover opens the shared tooltip"), Info)) return;
		const bool bExternal = Location == EPDInventoryLocation::Stash || Location == EPDInventoryLocation::LootContainer;
		TestEqual(TEXT("Actual hover sends the correct location"),
			CastChecked<UTextBlock>(Info->GetWidgetFromName(TEXT("Text_Rarity")))->GetText().ToString(),
			PDItemPresentation::MakeTooltipForLocation(Info, Item, Location,
				Location == EPDInventoryLocation::Inventory ? Model->FindQuickslot(Item) : INDEX_NONE,
				C.Local, bExternal ? Model->ViewData.ExternalTitle : FText::GetEmpty()).Category.ToString());
	};
	UPDItemActionMenuWidget* SharedMenu = nullptr;
	for (int32 Surface = 0; Surface < 5; ++Surface)
	{
		Screen->HideItemMenu();
		FindFProperty<FObjectProperty>(C.Commands->GetClass(), TEXT("OpenedStashAccess"))->SetObjectPropertyValue_InContainer(C.Commands, nullptr);
		auto* Opened = FindFProperty<FObjectProperty>(C.Commands->GetClass(), TEXT("OpenedContainer"));
		Opened->SetObjectPropertyValue_InContainer(C.Commands, nullptr);
		C.Commands->OnOpenedContainerChanged.Broadcast();
		ActiveLoot = nullptr;
		auto Loaded = FPDItemInstance::MakeNew(Weapon->ItemId, 1);
		Loaded.LoadedAmmo = 7;
		Loaded.LoadedAmmoItemId = Weapon->FindTrait<UPDItemMagazineTrait>()->StartingAmmoItemId;
		const auto Consumable = FPDItemInstance::MakeNew(Heal->ItemId, 3);
		const auto Location = Surface == 0 ? EPDInventoryLocation::Inventory : Surface == 1 ? EPDInventoryLocation::Equipment
			: Surface == 2 ? EPDInventoryLocation::Stash : EPDInventoryLocation::LootContainer;
		const auto ConsumableActions = PDItemPresentation::MakeActions(C.Instance, Consumable, Location);
		TestEqual(TEXT("Consumable use is available only in the bag"), ConsumableActions.bUse, Surface == 0);
		TestEqual(TEXT("Quickslot registration is available only in the bag"), ConsumableActions.bQuickslot, Surface == 0);
		TestEqual(TEXT("Stacks can be split in every storage location"), ConsumableActions.bSplit, Surface != 1);
		FPDItemContainerEntry Source;
		Source.SlotIndex = Surface == 2 ? 83 : 0;
		Source.Item = Loaded;
		FPDPersonalItemSnapshot Seed;
		if (Surface == 0) Seed.Inventory = {Source};
		if (Surface == 1) Seed.Equipment = {Source};
		if (Surface == 2) Seed.Stash = {Source};
		if (!TestTrue(TEXT("Surface snapshot restored"), C.Inventory->ServerApplySnapshot(Seed, C.Error))) return false;
		if (Surface == 2) C.OpenStash();
		if (Surface >= 3)
		{
			auto* Owner = C.Instance->GetWorld()->SpawnActor<AActor>();
			ActiveLoot = Surface == 3 ? NewObject<UPDCorpseLootComponent>(Owner) : NewObject<UPDLootContainerComponent>(Owner);
			ActiveLoot->SetRollLootAtBeginPlay(false);
			ActiveLoot->RegisterComponent();
			ActiveLoot->SetCatalogOverride(Catalog);
			ActiveLoot->ServerAddItem(Loaded);
			ActiveLoot->ServerAddItem(Consumable);
			ActiveLoot->ServerBeginViewing(C.State);
			Opened->SetObjectPropertyValue_InContainer(C.Commands, ActiveLoot);
			C.Commands->OnOpenedContainerChanged.Broadcast();
			auto* Unknown = FindTile(Grid(TEXT("ExternalGrid")), Loaded.InstanceId);
			if (!TestNotNull(TEXT("Unknown loot tile exists"), Unknown)) return false;
			Unknown->TakeWidget()->OnMouseButtonDown(FGeometry(), RightClick);
			TestTrue(TEXT("Unknown loot cannot open a menu"), !Menu() || !Menu()->IsInViewport());
			ActiveLoot->ServerRevealItemKindFor(C.State, Weapon->ItemId);
		}
		UWidget* StableSource = nullptr;
		if (Surface == 1)
		{
			auto* Equipment = CastChecked<UPDEquipmentPanelWidget>(Screen->GetWidgetFromName(TEXT("Widget_EquipmentPanel")));
			auto* Slot = CastChecked<UPDEquipmentSlotWidget>(Equipment->GetWidgetFromName(TEXT("Slot_PrimaryWeapon")));
			StableSource = Slot;
			CheckTooltip(Slot->TakeWidget(), Loaded, Location);
			TestTrue(TEXT("Equipment receives real right click"), Slot->TakeWidget()->OnMouseButtonDown(FGeometry(), RightClick).IsEventHandled());
		}
		else
		{
			auto* Tile = FindTile(Grid(Surface == 0 ? TEXT("BagGrid") : TEXT("ExternalGrid")), Loaded.InstanceId);
			if (!TestNotNull(TEXT("Actual source tile exists"), Tile)) return false;
			StableSource = Tile;
			const auto OriginalSlate = Tile->TakeWidget();
			auto* OriginalSlot = Tile->Slot.Get();
			Model->Refresh();
			TestTrue(TEXT("Unchanged refresh retains the source item widget"), Tile == FindTile(Grid(Surface == 0 ? TEXT("BagGrid") : TEXT("ExternalGrid")), Loaded.InstanceId));
			TestTrue(TEXT("Unchanged refresh retains the source Slate widget and canvas slot"), Tile->TakeWidget() == OriginalSlate && Tile->Slot == OriginalSlot);
			CheckTooltip(Tile->TakeWidget(), Loaded, Location);
			TestTrue(TEXT("Source receives real right click"), Tile->TakeWidget()->OnMouseButtonDown(FGeometry(), RightClick).IsEventHandled());
		}
		if (!TestNotNull(TEXT("Right click opens the configured menu"), Menu())) return false;
		TestTrue(TEXT("Menu is mounted"), Menu()->IsInViewport());
		if (!SharedMenu) SharedMenu = Menu();
		TestTrue(TEXT("All surfaces reuse one menu instance"), SharedMenu == Menu());
		const TCHAR* Captures[] = {TEXT("CommonActions-Bag.png"), TEXT("CommonActions-Equipment.png"), TEXT("CommonActions-Stash.png"),
			TEXT("CommonActions-Corpse.png"), TEXT("CommonActions-Box.png")};
		TestTrue(TEXT("Actual screen and mounted context menu render"), PDInventoryControlsTests::Capture(Layers, Captures[Surface], FVector2D(1280, 720), 0.f));
		TestEqual(TEXT("Every loaded weapon exposes unloading"), Button(TEXT("Button_UnloadAmmo"))->GetVisibility(), ESlateVisibility::Visible);
		TestEqual(TEXT("Only external stores expose take"), PDItemPresentation::MakeActions(C.Instance, Loaded, Location).bTake, Surface >= 2);
		const auto StableSlate = StableSource->TakeWidget();
		bDelayReply = true;
		Button(TEXT("Button_UnloadAmmo"))->OnClicked.Broadcast();
		TestTrue(TEXT("Every source waits for its delayed reply"), Model->IsRequestPending());
		(Screen->* &FInventoryPresentationNativeAccess::NativeTick)(FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform()), .016f);
		TestTrue(TEXT("Pending requests keep the whole work area visually enabled"), Screen->GetWidgetFromName(TEXT("Panel_WorkArea"))->GetIsEnabled());
		TestTrue(TEXT("Pending requests retain the same source Slate widget"), StableSource->TakeWidget() == StableSlate);
		const TCHAR* PendingCaptures[] = {TEXT("Pending-Bag.png"), TEXT("Pending-Equipment.png"), TEXT("Pending-Stash.png"),
			TEXT("Pending-Corpse.png"), TEXT("Pending-Box.png")};
		TestTrue(TEXT("Every pending surface renders with the work area enabled"), PDInventoryControlsTests::Capture(Layers, PendingCaptures[Surface], FVector2D(1280, 720), 0.f));
		const int32 PendingRequests = Requests;
		StableSlate->OnMouseButtonDown(ItemGeometry, ShiftClick);
		StableSlate->OnMouseButtonUp(ItemGeometry, ShiftClick);
		Screen->RequestItemAction(EPDItemAction::UnloadAmmo, Loaded, Source.SlotIndex, Location);
		Screen->RequestQuickTransfer(Loaded, Source.SlotIndex, Location);
		Screen->RequestUnloadAmmo(Loaded, Source.SlotIndex, Surface == 2);
		TestNull(TEXT("Pending request cannot begin another drag"), Screen->BeginDrag(Loaded, Source.SlotIndex, Surface == 1, Surface >= 2));
		TestEqual(TEXT("Delayed requests block duplicate actions on all five surfaces"), Requests, PendingRequests);
		bDelayReply = false;
		auto Result = UPDInventoryComponent::IsContainerCommand(Last.Type) ? C.Inventory->ServerExecuteContainerCommand(Last, *ActiveLoot)
			: UPDInventoryComponent::IsStashCommand(Last.Type) ? C.Inventory->ServerExecuteStashCommand(Last) : C.Inventory->ServerExecuteCommand(Last);
		Result.RequestId = Requests;
		C.Commands->OnCommandCompleted.Broadcast(Result);
		TestFalse(TEXT("Matching result and replication release input"), Model->IsRequestPending());
		if (Surface != 1)
		{
			auto* Updated = FindTile(Grid(Surface == 0 ? TEXT("BagGrid") : TEXT("ExternalGrid")), Loaded.InstanceId);
			TestTrue(TEXT("Unloading updates the existing tile instead of replacing it"), Updated == StableSource);
			if (Updated) TestEqual(TEXT("Reused source tile shows the authoritative ammunition"), Updated->GetItem().LoadedAmmo, 0);
		}
		const auto& ActualSource = ActiveLoot ? ActiveLoot->GetContainer() : Surface == 1 ? C.Inventory->GetEquipment()
			: Surface == 2 ? C.Inventory->GetStash() : C.Inventory->GetContainer();
		TestEqual(TEXT("UI action emptied the correct source weapon"), ActualSource.FindByInstanceId(Loaded.InstanceId)->LoadedAmmo, 0);
		const auto& Destination = Surface == 1 ? C.Inventory->GetContainer() : ActualSource;
		TestEqual(TEXT("UI action returned ammunition to the agreed destination"), Destination.CountByItemId(Loaded.LoadedAmmoItemId), 7);
		if (Surface != 1)
		{
			const auto Entries = ActualSource.GetEntries();
			const auto* Ammo = Entries.FindByPredicate([&](const auto& E) { return E.Item.ItemId == Loaded.LoadedAmmoItemId; });
			if (!TestNotNull(TEXT("Returned ammo has a real source slot"), Ammo)) return false;
			Screen->ShowItemMenuAtLocation(Ammo->Item, Ammo->SlotIndex, Location, FVector2D::ZeroVector);
			Button(TEXT("Button_Split"))->OnClicked.Broadcast();
			TestTrue(TEXT("Common split opens a quantity request"), Model->QuantityRequest.Id != 0);
			TestTrue(TEXT("Common split accepts the chosen quantity"), Model->ConfirmQuantity(Model->QuantityRequest.Id, 3));
			TestEqual(TEXT("Menu split affects the correct source"), ActualSource.FindBySlot(Ammo->SlotIndex)->Quantity, 4);
			TestEqual(TEXT("Menu split conserves ammunition"), ActualSource.CountByItemId(Loaded.LoadedAmmoItemId), 7);
		}
		Screen->ShowItemMenuAtLocation(*ActualSource.FindByInstanceId(Loaded.InstanceId), Source.SlotIndex, Location, FVector2D::ZeroVector);
		TestEqual(TEXT("Menu reuse clears unavailable unload action"), Button(TEXT("Button_UnloadAmmo"))->GetVisibility(), ESlateVisibility::Collapsed);
		if (Surface >= 2)
		{
			TestFalse(TEXT("External menu is never treated as a bag hotkey target"), Menu()->IsBagItemMenu());
			TestEqual(TEXT("External items cannot be used before taking"), Button(TEXT("Button_Use"))->GetVisibility(), ESlateVisibility::Collapsed);
			TestEqual(TEXT("External items cannot be quickslotted before taking"), Button(TEXT("Button_Quickslot"))->GetVisibility(), ESlateVisibility::Collapsed);
			if (Surface >= 3)
			{
				TestEqual(TEXT("Shared loot does not offer discard"), Button(TEXT("Button_Drop"))->GetVisibility(), ESlateVisibility::Collapsed);
				TestEqual(TEXT("Shared loot does not offer sale"), Button(TEXT("Button_Sell"))->GetVisibility(), ESlateVisibility::Collapsed);
			}
			Button(TEXT("Button_Hold"))->OnClicked.Broadcast();
			TestNotNull(TEXT("Take action returns the item to the bag"), C.Inventory->GetContainer().FindByInstanceId(Loaded.InstanceId));
			TestNull(TEXT("Take action removes it from the correct external source"), ActualSource.FindByInstanceId(Loaded.InstanceId));
			if (!ActiveLoot) C.Inventory->ServerAddToStash(Consumable);
			auto* TransferTile = FindTile(Grid(TEXT("ExternalGrid")), Consumable.InstanceId);
			if (!TestNotNull(TEXT("External stack for Shift transfer"), TransferTile)) return false;
			const auto TransferSlate = TransferTile->TakeWidget();
			const int32 BeforeTransfer = Requests;
			if (ActiveLoot)
			{
				TransferSlate->OnMouseButtonDown(ItemGeometry, ShiftClick);
				TransferSlate->OnMouseButtonUp(ItemGeometry, ShiftClick);
				TestEqual(TEXT("Shift click cannot take uninvestigated loot"), Requests, BeforeTransfer);
				ActiveLoot->ServerRevealItemKindFor(C.State, Consumable.ItemId);
			}
			TransferSlate->OnMouseButtonDown(ItemGeometry, ShiftClick);
			TestEqual(TEXT("Shift press can still become a drag"), Requests, BeforeTransfer);
			TransferSlate->OnMouseButtonUp(ItemGeometry, ShiftClick);
			TestEqual(TEXT("Shift click sends one request from stash, corpse or box"), Requests, BeforeTransfer + 1);
			TestNull(TEXT("Shift transfer removes the correct external stack"), ActualSource.FindByInstanceId(Consumable.InstanceId));
			TestEqual(TEXT("Shift transfer takes the whole stack"), C.Inventory->GetContainer().CountByItemId(Consumable.ItemId), 3);
			for (int32 EquipIndex = 0; EquipIndex < 3; ++EquipIndex)
			{
				const auto Incoming = FPDItemInstance::MakeNew(Weapon->ItemId, 1);
				if (ActiveLoot) { ActiveLoot->ServerAddItem(Incoming); ActiveLoot->ServerRevealItemKindFor(C.State, Weapon->ItemId); }
				else C.Inventory->ServerAddToStash(Incoming);
				int32 IncomingSlot = INDEX_NONE;
				if (!TestNotNull(TEXT("Incoming equipment has a real external source"), ActualSource.FindByInstanceId(Incoming.InstanceId, &IncomingSlot))) return false;
				Screen->ShowItemMenuAtLocation(Incoming, IncomingSlot, Location, FVector2D::ZeroVector);
				Button(TEXT("Button_Equip"))->OnClicked.Broadcast();
				TestEqual(TEXT("Common equipment command retains its source"), Last.Type, Surface == 2
					? EPDInventoryCommandType::TakeFromStashToEquipment : EPDInventoryCommandType::TakeFromContainerToEquipment);
				TestEqual(TEXT("Empty compatible slots precede replacement"), Last.TargetSlot, EquipIndex == 1 ? 1 : 0);
				TestTrue(TEXT("Menu equipment commands use the common replacement rule"), Last.bAllowEquipmentSwap);
				TestEqual(TEXT("External equip button changes the intended slot"), C.Inventory->GetEquipment().FindBySlot(Last.TargetSlot)->InstanceId, Incoming.InstanceId);
				TestNull(TEXT("Equipped item leaves the correct external source"), ActualSource.FindByInstanceId(Incoming.InstanceId));
			}
		}
		else
		{
			Button(TEXT("Button_Equip"))->OnClicked.Broadcast();
			if (Surface == 0) TestEqual(TEXT("Bag equip button uses the common equipment transaction"),
				C.Inventory->GetEquipment().FindBySlot(0)->InstanceId, Loaded.InstanceId);
			else
			{
				TestNull(TEXT("Equipment menu unequips the selected source"), C.Inventory->GetEquipment().FindBySlot(0));
				TestNotNull(TEXT("Unequipped item returns to bag"), C.Inventory->GetContainer().FindByInstanceId(Loaded.InstanceId));
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryIncrementalTest, "PADO.UI.Inventory.IncrementalPresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryIncrementalTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	C.Local->ViewportClient = C.Instance->GetWorldContext()->GameViewport;
	auto* Screen = CreateWidget<UPDInventoryScreenWidget>(C.Controller, GetDefault<UPDInventoryUISettings>()->InventoryScreenClass.LoadSynchronous());
	const auto ScreenSlate = Screen->TakeWidget();
	Screen->ActivateWidget();
	ON_SCOPE_EXIT { Screen->DeactivateWidget(); };
	auto* Model = Screen->GetInventoryViewModel();
	auto* Grid = CastChecked<UPDInventorySlotGridWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("BagGrid"))->GetObjectPropertyValue_InContainer(Screen));
	const auto Id = C.Seed.Inventory[0].Item.InstanceId;
	const auto FindTile = [Grid](const FGuid& InstanceId) -> UPDInventoryItemWidget*
	{
		const auto* Found = Grid->ItemWidgets.FindByPredicate([&](const auto& Tile) { return Tile->GetItem().InstanceId == InstanceId; });
		return Found ? Found->Get() : nullptr;
	};
	auto* Tile = FindTile(Id);
	if (!TestNotNull(TEXT("Initial bag tile"), Tile)) return false;
	const auto TileSlate = Tile->TakeWidget();
	auto* CanvasSlot = CastChecked<UCanvasPanelSlot>(Tile->Slot);
	const auto Cells = Grid->CellWidgets;
	Model->SelectItem(Tile->GetItem(), Tile->GetSlotIndex());
	Tile->AccentMotion.Advance(*Tile, .08f);
	const float AccentElapsed = Tile->AccentMotion.Elapsed;
	Model->Refresh();
	TestTrue(TEXT("No-op refresh retains tile, Slate and canvas slot"), FindTile(Id) == Tile && Tile->TakeWidget() == TileSlate && Tile->Slot == CanvasSlot);
	TestTrue(TEXT("No-op refresh retains empty cells"), Cells == Grid->CellWidgets);
	TestTrue(TEXT("No-op refresh preserves selection"), Tile->bSelected);
	TestEqual(TEXT("No-op refresh does not restart selection animation"), Tile->AccentMotion.Elapsed, AccentElapsed);
	Screen->ShowTooltip(Tile->GetItem());
	auto* Info = CastChecked<UPDItemTooltipWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("Tooltip"))->GetObjectPropertyValue_InContainer(Screen));
	TestEqual(TEXT("Initial hover card is shown"), Info->GetVisibility(), ESlateVisibility::HitTestInvisible);
	C.Seed.Stash[0].Item.Quantity += 1;
	TestTrue(TEXT("Unrelated stash change applied"), C.Inventory->ServerApplySnapshot(C.Seed, C.Error));
	TestEqual(TEXT("Unrelated changes preserve a visible hover card"), Info->GetVisibility(), ESlateVisibility::HitTestInvisible);
	C.Seed.Inventory[0].Item.Quantity = 9;
	TestTrue(TEXT("Quantity change applied"), C.Inventory->ServerApplySnapshot(C.Seed, C.Error));
	TestTrue(TEXT("Quantity change reuses the selected tile"), FindTile(Id) == Tile && Tile->bSelected);
	TestEqual(TEXT("Reused tile carries the new quantity"), Tile->GetItem().Quantity, 9);
	TestEqual(TEXT("Quantity changes update the hover card without closing it"), Info->GetVisibility(), ESlateVisibility::HitTestInvisible);
	const FVector2D PreviousPosition = CanvasSlot->GetPosition();
	C.Seed.Inventory[0].SlotIndex = 1;
	TestTrue(TEXT("Slot move applied"), C.Inventory->ServerApplySnapshot(C.Seed, C.Error));
	TestTrue(TEXT("Moving retains the tile, Slate and canvas slot"), FindTile(Id) == Tile && Tile->TakeWidget() == TileSlate && Tile->Slot == CanvasSlot);
	TestEqual(TEXT("Moved tile routes future commands to its new source slot"), Tile->GetSlotIndex(), 1);
	TestTrue(TEXT("Moving changes only the canvas position"), CanvasSlot->GetPosition() != PreviousPosition);
	TestEqual(TEXT("Moving the hovered source clears its old hover card"), Info->GetVisibility(), ESlateVisibility::Collapsed);
	const auto OtherId = C.Seed.Inventory[1].Item.InstanceId;
	auto* OtherTile = FindTile(OtherId);
	const auto OtherSlate = OtherTile->TakeWidget();
	OtherSlate->OnMouseEnter(FGeometry(), FPointerEvent());
	C.Seed.Inventory.RemoveAt(1);
	TestTrue(TEXT("Removed stack applied"), C.Inventory->ServerApplySnapshot(C.Seed, C.Error));
	TestNull(TEXT("Removed tile leaves the grid"), FindTile(OtherId));
	TestEqual(TEXT("Removed tile returns to the pool"), Grid->ItemWidgetPool.GetActiveWidgets().Num(), 1);
	C.Seed.Inventory.Add(Entry(2, 4));
	TestTrue(TEXT("New stack applied"), C.Inventory->ServerApplySnapshot(C.Seed, C.Error));
	auto* Reused = FindTile(C.Seed.Inventory[1].Item.InstanceId);
	TestTrue(TEXT("A new stack reuses the released UObject and Slate widget"), Reused == OtherTile && Reused->TakeWidget() == OtherSlate);
	TestFalse(TEXT("Pooled tiles do not inherit selection"), Reused->bSelected);
	TestFalse(TEXT("Pooled tiles do not inherit unknown-loot state"), Reused->bUnrevealed);
	TestFalse(TEXT("Pooled tiles do not inherit Slate hover state"), Reused->IsHovered());
	// Search/filter/column changes use the same reconciler as bag, stash and NPC trade grids.
	C.OpenStash();
	auto* External = CastChecked<UPDInventorySlotGridWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("ExternalGrid"))->GetObjectPropertyValue_InContainer(Screen));
	auto* StashTile = External->ItemWidgets[0].Get();
	const auto StashSlate = StashTile->TakeWidget();
	External->SetColumnOverride(3);
	Model->Refresh(true);
	TestTrue(TEXT("Changing stash columns retains its item and Slate widgets"), External->ItemWidgets[0] == StashTile && StashTile->TakeWidget() == StashSlate);
	Model->SetStashSearch(FText::FromString(TEXT("no matching item")));
	TestEqual(TEXT("Filtering releases invisible tiles"), External->ItemWidgets.Num(), 0);
	Model->SetStashSearch(FText::GetEmpty());
	TestTrue(TEXT("Clearing the filter reuses the pooled stash tile"), External->ItemWidgets[0] == StashTile);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryInputParityTest, "PADO.UI.Inventory.InputParity.EquipmentAndTransfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryInputParityTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	for (int32 Surface = 0; Surface < 4; ++Surface)
	{
		FContext C;
		auto* Catalog = UPDItemCatalogSubsystem::GetCatalog(C.Instance);
		auto* Weapon = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/DA_Item_AssaultRifle"));
		if (!TestNotNull(TEXT("Parity uses the actual weapon catalog"), Catalog) || !TestNotNull(TEXT("Actual weapon definition"), Weapon)) return false;
		C.Inventory->SetCatalogOverride(Catalog);
		C.Model->BeginView(4, 3);
		if (Surface == 1) C.OpenStash();
		UPDLootContainerComponent* Loot = nullptr;
		if (Surface >= 2)
		{
			auto* Owner = C.Instance->GetWorld()->SpawnActor<AActor>();
			Loot = Surface == 2 ? NewObject<UPDCorpseLootComponent>(Owner) : NewObject<UPDLootContainerComponent>(Owner);
			Loot->SetRollLootAtBeginPlay(false); Loot->RegisterComponent(); Loot->SetCatalogOverride(Catalog);
			FindFProperty<FObjectProperty>(C.Commands->GetClass(), TEXT("OpenedContainer"))->SetObjectPropertyValue_InContainer(C.Commands, Loot);
			C.Commands->OnOpenedContainerChanged.Broadcast();
		}
		const auto Location = Surface == 0 ? EPDInventoryLocation::Inventory : Surface == 1 ? EPDInventoryLocation::Stash : EPDInventoryLocation::LootContainer;
		const auto Incoming = FPDItemInstance::MakeNew(Weapon->ItemId, 1);
		const auto Old = FPDItemInstance::MakeNew(Weapon->ItemId, 1);
		const auto Other = FPDItemInstance::MakeNew(Weapon->ItemId, 1);
		const int32 SourceSlot = Surface == 1 ? 83 : 0;
		const auto At = [](int32 Slot, const FPDItemInstance& Item) { FPDItemContainerEntry E; E.SlotIndex = Slot; E.Item = Item; return E; };
		int32 Requests = 0;
		FPDInventoryCommand Last;
		FPDInventoryCommandResult LastResult;
		FPDInventoryViewModelTestAccess::SetSender(*C.Model, [&](const FPDInventoryCommand& Command)
		{
			Last = Command;
			LastResult = Loot && UPDInventoryComponent::IsContainerCommand(Command.Type) ? C.Inventory->ServerExecuteContainerCommand(Command, *Loot)
				: UPDInventoryComponent::IsStashCommand(Command.Type) ? C.Inventory->ServerExecuteStashCommand(Command) : C.Inventory->ServerExecuteCommand(Command);
			LastResult.RequestId = ++Requests;
			C.Commands->OnCommandCompleted.Broadcast(LastResult);
			return Requests;
		});
		const auto RestoreSource = [&](const FPDItemInstance& Item, TArray<FPDItemContainerEntry> Equipped, bool bFillBag = false)
		{
			FPDPersonalItemSnapshot Seed;
			if (Surface == 0) Seed.Inventory = {At(SourceSlot, Item)};
			if (Surface == 1) Seed.Stash = {At(SourceSlot, Item)};
			Seed.Equipment = MoveTemp(Equipped);
			if (bFillBag)
			{
				const FGameplayTag Ammo = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Basic"));
				for (int32 Slot = 0; Slot < C.Inventory->GetBaseSlotCapacity(); ++Slot)
					Seed.Inventory.Add(At(Slot, FPDItemInstance::MakeNew(Ammo, 1)));
			}
			check(C.Inventory->ServerApplySnapshot(Seed, C.Error));
			if (Loot)
			{
				Loot->ServerCommitContainer(FPDItemContainer(8, FPDItemContainer::UnlimitedWeight));
				Loot->ServerAddItem(Item); Loot->ServerBeginViewing(C.State); Loot->ServerRevealItemKindFor(C.State, Item.ItemId);
			}
		};
		const auto Restore = [&](bool bOccupied)
		{
			RestoreSource(Incoming, bOccupied ? TArray{At(0, Old), At(1, Other)} : TArray<FPDItemContainerEntry>());
		};
		FPDInventoryDragData Drag;
		Drag.Item = Incoming; Drag.SourceSlot = SourceSlot; Drag.bFromContainer = Surface != 0;
		Drag.SourceLocation = Location; Drag.SourceContainer = Loot;
		for (bool bOccupied : {false, true})
		{
			FPDInventoryCommand MenuCommand;
			for (int32 Input = 0; Input < 2; ++Input)
			{
				Restore(bOccupied);
				if (Input == 0) C.Model->RequestItemAction(EPDItemAction::Equip, Incoming, SourceSlot, Location);
				else
				{
					TestTrue(TEXT("Drag preview accepts the same compatible occupied slot as the menu"), C.Model->CanDropOnEquipmentSlot(Drag, 0));
					TestTrue(TEXT("Drag submits the same equipment intent"), C.Model->DropOnEquipmentSlot(Drag, 0));
				}
				if (Input == 0) MenuCommand = Last;
				TestEqual(TEXT("Every equipment input reaches the same server command"), Last.Type, MenuCommand.Type);
				TestEqual(TEXT("Every input retains the same source identity"), Last.ExpectedSourceId, MenuCommand.ExpectedSourceId);
				TestEqual(TEXT("Every input checks the same target identity"), Last.ExpectedTargetId, MenuCommand.ExpectedTargetId);
				TestEqual(TEXT("Every input has the same replacement rule"), Last.bAllowEquipmentSwap, MenuCommand.bAllowEquipmentSwap);
				TestEqual(TEXT("Every input binds the same container"), Last.ExpectedContainer.Get(), MenuCommand.ExpectedContainer.Get());
				TestEqual(TEXT("Equipment applied through the real inventory"), LastResult.Status, EPDInventoryCommandStatus::Applied);
				TestEqual(TEXT("Incoming equipment reaches the intended slot"), C.Inventory->GetEquipment().FindBySlot(0)->InstanceId, Incoming.InstanceId);
				if (bOccupied) TestNotNull(TEXT("Replaced equipment is retained in the bag"), C.Inventory->GetContainer().FindByInstanceId(Old.InstanceId));
			}
		}
		if (Surface != 0)
		{
			Restore(false);
			C.Model->QuickMove(Incoming, SourceSlot, true);
			TestEqual(TEXT("Incoming quick transfer chooses a free weapon slot directly"), Last.Type,
				Surface == 1 ? EPDInventoryCommandType::TakeFromStashToEquipment : EPDInventoryCommandType::TakeFromContainerToEquipment);
			TestFalse(TEXT("Quick transfer never authorizes an equipment swap"), Last.bAllowEquipmentSwap);
			TestNotNull(TEXT("Incoming weapon reaches equipment without a bag stop"), C.Inventory->GetEquipment().FindByInstanceId(Incoming.InstanceId));
			TestNull(TEXT("Direct equip does not occupy a bag slot"), C.Inventory->GetContainer().FindByInstanceId(Incoming.InstanceId));

			Restore(true);
			C.Model->QuickMove(Incoming, SourceSlot, true);
			TestEqual(TEXT("Quick move deliberately falls back to the bag when all equipment slots are occupied"), Last.Type,
				Surface == 1 ? EPDInventoryCommandType::TakeFromStash : EPDInventoryCommandType::TakeFromContainer);
			TestEqual(TEXT("Quick move never replaces equipment as a side effect"), C.Inventory->GetEquipment().FindBySlot(0)->InstanceId, Old.InstanceId);
			TestNotNull(TEXT("Quick move fallback keeps the incoming item"), C.Inventory->GetContainer().FindByInstanceId(Incoming.InstanceId));
			Restore(true);
			C.Model->RequestItemAction(EPDItemAction::Take, Incoming, SourceSlot, Location);
			const auto MenuTake = Last;
			Restore(true);
			TestTrue(TEXT("Explicit inventory drop submits transfer"), C.Model->DropOnInventorySlot(Drag, INDEX_NONE, false));
			TestEqual(TEXT("Take menu and drag share a transfer command"), Last.Type, MenuTake.Type);
			TestEqual(TEXT("Take menu and drag share the original container"), Last.ExpectedContainer.Get(), MenuTake.ExpectedContainer.Get());
		}
		const TCHAR* WearableTags[] = {TEXT("Item.Id.Equipment.Helmet.Basic"), TEXT("Item.Id.Equipment.Vest.Basic"), TEXT("Item.Id.Equipment.Backpack.Basic")};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(WearableTags); ++Index)
		{
			const int32 TargetSlot = Index + 2;
			const auto Gear = FPDItemInstance::MakeNew(FGameplayTag::RequestGameplayTag(WearableTags[Index]), 1);
			const auto Worn = FPDItemInstance::MakeNew(Gear.ItemId, 1);
			RestoreSource(Gear, {}, Surface != 0);
			TestTrue(TEXT("Quick move hint names the wearable slot"), C.Model->GetQuickTransferHint(Gear, Location).ToString()
				.Contains(PDInventoryUI::GetEquipmentSlotLabel(TargetSlot).ToString()));
			C.Model->RequestQuickTransfer(Gear, SourceSlot, Location);
			TestEqual(TEXT("Quick wear request is applied"), LastResult.Status, EPDInventoryCommandStatus::Applied);
			TestEqual(TEXT("Quick move uses the matching wearable slot"), Last.TargetSlot, TargetSlot);
			TestFalse(TEXT("Quick wear never authorizes replacement"), Last.bAllowEquipmentSwap);
			TestNotNull(TEXT("Quick wear equips directly even when the receiving bag is full"), C.Inventory->GetEquipment().FindByInstanceId(Gear.InstanceId));
			TestNull(TEXT("Quick wear leaves no copy in the bag"), C.Inventory->GetContainer().FindByInstanceId(Gear.InstanceId));
			RestoreSource(Gear, {At(TargetSlot, Worn)});
			const int32 Before = Requests;
			C.Model->RequestQuickTransfer(Gear, SourceSlot, Location);
			TestEqual(TEXT("Occupied gear quick moves to the bag only from outside"), Requests, Before + (Surface != 0 ? 1 : 0));
			TestNotNull(TEXT("Spare wearable remains in the bag"), C.Inventory->GetContainer().FindByInstanceId(Gear.InstanceId));
			TestNotNull(TEXT("Worn gear is never replaced by quick move"), C.Inventory->GetEquipment().FindByInstanceId(Worn.InstanceId));
			if (Surface != 0 && TargetSlot == 2)
			{
				RestoreSource(Gear, {At(TargetSlot, Worn)}, true);
				C.Model->RequestQuickTransfer(Gear, SourceSlot, Location);
				TestEqual(TEXT("Occupied helmet slot and full bag reject the transfer"), LastResult.ContainerResult, EPDItemContainerResult::NotEnoughSlots);
				const auto& SourceContainer = Loot ? Loot->GetContainer() : C.Inventory->GetStash();
				TestNotNull(TEXT("Rejected wearable stays at the source"), SourceContainer.FindByInstanceId(Gear.InstanceId));
			}
		}
		if (Loot)
		{
			auto* Owner = C.Instance->GetWorld()->SpawnActor<AActor>();
			auto* Replacement = NewObject<UPDLootContainerComponent>(Owner);
			FindFProperty<FObjectProperty>(C.Commands->GetClass(), TEXT("OpenedContainer"))->SetObjectPropertyValue_InContainer(C.Commands, Replacement);
			C.Commands->OnOpenedContainerChanged.Broadcast();
			const int32 Before = Requests;
			TestFalse(TEXT("A drag from a closed/replaced container has no valid preview"), C.Model->CanDropOnEquipmentSlot(Drag, 0));
			TestFalse(TEXT("A stale drag cannot execute against another container"), C.Model->DropOnEquipmentSlot(Drag, 0));
			TestEqual(TEXT("Stale drags send no request"), Requests, Before);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryRecoveryTest, "PADO.UI.Inventory.Recovery.AllSurfaces",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryRecoveryTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	for (int32 Surface = 0; Surface < 5; ++Surface)
	{
		FContext C;
		auto* Catalog = UPDItemCatalogSubsystem::GetCatalog(C.Instance);
		auto* Weapon = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/DA_Item_AssaultRifle"));
		if (!TestNotNull(TEXT("Actual recovery weapon"), Weapon) || !TestNotNull(TEXT("Actual recovery catalog"), Catalog)) return false;
		C.Inventory->SetCatalogOverride(Catalog);
		auto Item = FPDItemInstance::MakeNew(Weapon->ItemId, 1);
		Item.LoadedAmmo = 7; Item.LoadedAmmoItemId = Weapon->FindTrait<UPDItemMagazineTrait>()->StartingAmmoItemId;
		FPDPersonalItemSnapshot Seed;
		FPDItemContainerEntry Source; Source.Item = Item; Source.SlotIndex = Surface == 2 ? 83 : 0;
		if (Surface == 0) Seed.Inventory = {Source};
		if (Surface == 1) Seed.Equipment = {Source};
		if (Surface == 2) Seed.Stash = {Source};
		if (!TestTrue(TEXT("Recovery source restored"), C.Inventory->ServerApplySnapshot(Seed, C.Error))) return false;
		C.Model->BeginView(.5f, 3.f);
		if (Surface == 2) C.OpenStash();
		UPDLootContainerComponent* Loot = nullptr;
		if (Surface >= 3)
		{
			auto* Owner = C.Instance->GetWorld()->SpawnActor<AActor>();
			Loot = Surface == 3 ? NewObject<UPDCorpseLootComponent>(Owner) : NewObject<UPDLootContainerComponent>(Owner);
			Loot->SetRollLootAtBeginPlay(false); Loot->RegisterComponent(); Loot->SetCatalogOverride(Catalog);
			Loot->ServerAddItem(Item); Loot->ServerBeginViewing(C.State); Loot->ServerRevealItemKindFor(C.State, Item.ItemId);
			FindFProperty<FObjectProperty>(C.Commands->GetClass(), TEXT("OpenedContainer"))->SetObjectPropertyValue_InContainer(C.Commands, Loot);
			C.Commands->OnOpenedContainerChanged.Broadcast();
		}
		const auto Location = Surface == 0 ? EPDInventoryLocation::Inventory : Surface == 1 ? EPDInventoryLocation::Equipment
			: Surface == 2 ? EPDInventoryLocation::Stash : EPDInventoryLocation::LootContainer;
		const auto& SourceContainer = Loot ? Loot->GetContainer() : Surface == 1 ? C.Inventory->GetEquipment()
			: Surface == 2 ? C.Inventory->GetStash() : C.Inventory->GetContainer();
		int32 Requests = 0;
		FPDInventoryViewModelTestAccess::SetSender(*C.Model, [&](const FPDInventoryCommand&) { return ++Requests; });
		const auto Send = [&] { C.Model->RequestItemAction(EPDItemAction::UnloadAmmo, Item, Source.SlotIndex, Location); };
		const auto Reply = [&](int32 Id)
		{
			FPDInventoryCommandResult Result; Result.RequestId = Id; Result.Revision = C.Inventory->GetRevision();
			Result.Status = EPDInventoryCommandStatus::Rejected; Result.ContainerResult = EPDItemContainerResult::NotEnoughSlots;
			C.Commands->OnCommandCompleted.Broadcast(Result);
		};
		Send(); Send();
		TestEqual(TEXT("Every source blocks duplicate input"), Requests, 1);
		TestTrue(TEXT("Every source exposes pending immediately"), C.Model->bRequestPending && !C.Model->StatusText.IsEmpty());
		C.Model->Advance(1.f);
		TestFalse(TEXT("Pending notice cannot expire before the reply"), C.Model->StatusText.IsEmpty());
		Reply(1);
		TestFalse(TEXT("Rejection releases every source"), C.Model->bRequestPending);
		TestFalse(TEXT("Rejection explains the reason"), C.Model->StatusText.IsEmpty());
		TestEqual(TEXT("Failure preserves loaded ammunition"), SourceContainer.FindByInstanceId(Item.InstanceId)->LoadedAmmo, 7);
		Send();
		AddExpectedError(TEXT("Inventory request 2 got no result"), EAutomationExpectedErrorFlags::Contains, 1);
		C.Model->Advance(10.f);
		TestFalse(TEXT("Timeout releases every source"), C.Model->bRequestPending);
		TestFalse(TEXT("Long-frame timeout retains its notice"), C.Model->StatusText.IsEmpty());
		Send(); Reply(2);
		TestTrue(TEXT("An old completion cannot release a new request"), C.Model->bRequestPending);
		Reply(3);
		TestFalse(TEXT("Current completion releases input"), C.Model->bRequestPending);
		FPDInventoryViewModelTestAccess::SetSender(*C.Model, [](const FPDInventoryCommand&) { return INDEX_NONE; });
		Send();
		TestFalse(TEXT("Failed dispatch never leaves a pending lock"), C.Model->bRequestPending);
		TestEqual(TEXT("Recovery never changes the source item"), SourceContainer.FindByInstanceId(Item.InstanceId)->LoadedAmmo, 7);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryBackPolicyTest, "PADO.UI.Navigation.ModalBackAndFocus",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryBackPolicyTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	C.Controller->PlayerInput = NewObject<UEnhancedPlayerInput>(C.Controller);
	C.Controller->InputComponent = NewObject<UEnhancedInputComponent>(C.Controller);
	auto* Viewport = C.Instance->GetWorldContext()->GameViewport.Get();
	C.Local->ViewportClient = Viewport;
	const auto ViewportWidget = SNew(SViewport);
	TSharedPtr<FSceneViewport> Scene = Viewport->CreateViewport(ViewportWidget);
	Viewport->Viewport = Scene.Get(); Scene->SetInitialSize(FIntPoint(1280, 720));
	const auto Layers = SNew(SGameLayerManager).SceneViewport(Scene.Get());
	Viewport->SetGameLayerManager(Layers);
	ViewportWidget->SetContent(Layers);
	const auto Window = SNew(SVirtualWindow).Size(FVector2D(1280, 720)); Window->SetContent(ViewportWidget);
	FSlateApplication::Get().RegisterVirtualWindow(Window);
	auto* UI = C.Local->GetSubsystem<UPDUISubsystem>();
	auto* Layout = CreateWidget<UPDPrimaryLayoutWidget>(C.Controller, GetDefault<UPDUISettings>()->PrimaryLayoutClass.LoadSynchronous());
	Layout->TakeWidget();
	FindFProperty<FObjectProperty>(UI->GetClass(), TEXT("PrimaryLayout"))->SetObjectPropertyValue_InContainer(UI, Layout);
	Layout->AddToPlayerScreen();
	for (auto Layer : {EPDUILayer::GameMenu, EPDUILayer::Menu, EPDUILayer::Modal}) Layout->GetLayerStack(Layer)->SetTransitionDuration(0.f);
	ON_SCOPE_EXIT
	{
		for (auto Layer : {EPDUILayer::Modal, EPDUILayer::Menu, EPDUILayer::GameMenu}) Layout->GetLayerStack(Layer)->ClearWidgets();
		Layout->RemoveFromParent();
		FindFProperty<FObjectProperty>(UI->GetClass(), TEXT("PrimaryLayout"))->SetObjectPropertyValue_InContainer(UI, nullptr);
		FSlateApplication::Get().UnregisterVirtualWindow(Window); Window->SetContent(SNullWidget::NullWidget);
		Viewport->SetGameLayerManager(nullptr); Viewport->Viewport = nullptr; Scene.Reset();
	};
	auto* Screen = CastChecked<UPDInventoryScreenWidget>(UI->PushWidgetToLayer(EPDUILayer::GameMenu,
		GetDefault<UPDInventoryUISettings>()->InventoryScreenClass.LoadSynchronous()));
	C.OpenStash();
	const auto Slate = Screen->TakeWidget();
	const FKeyEvent Escape(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
	const FKeyEvent HeldEscape(EKeys::Escape, FModifierKeysState(), 0, true, 0, 0);
	auto* Model = Screen->GetInventoryViewModel();
	Model->RequestSplit(C.Seed.Inventory[0].Item, 0);
	auto* Quantity = Cast<UPDQuantityDialogWidget>(Layout->GetLayerStack(EPDUILayer::Modal)->GetActiveWidget());
	if (!TestNotNull(TEXT("The actual quantity modal opened"), Quantity)) return false;
	auto* ConfirmClass = LoadClass<UPDConfirmDialogWidget>(nullptr, TEXT("/Game/PADO/UI/Common/WBP_ConfirmDialog.WBP_ConfirmDialog_C"));
	auto* Confirm = CastChecked<UPDConfirmDialogWidget>(UI->PushWidgetToLayer(EPDUILayer::Modal, ConfirmClass));
	int32 Cancelled = 0;
	FPDConfirmDialogArgs Args;
	Args.Body = FText::FromString(TEXT("Back policy test")); Args.ConfirmText = FText::FromString(TEXT("Confirm")); Args.CancelText = FText::FromString(TEXT("Cancel"));
	Args.OnClosed = [&](EPDConfirmDialogResult Result) { if (Result == EPDConfirmDialogResult::Cancelled) ++Cancelled; };
	Confirm->Setup(MoveTemp(Args));
	Slate->OnPreviewKeyDown(FGeometry(), Escape);
	TestEqual(TEXT("Back from the underlying screen cancels only the top modal"), Cancelled, 1);
	TestFalse(TEXT("Top confirmation closed"), Confirm->IsActivated());
	TestTrue(TEXT("Underlying quantity dialog remains active"), Quantity->IsActivated());
	Slate->OnPreviewKeyDown(FGeometry(), HeldEscape);
	TestTrue(TEXT("Holding Escape cannot also close the next modal"), Quantity->IsActivated());
	Slate->OnPreviewKeyDown(FGeometry(), Escape);
	TestFalse(TEXT("The next press cancels quantity"), Quantity->IsActivated());
	TestEqual(TEXT("Quantity cancellation clears its pending prompt"), Model->QuantityRequest.Id, int64(0));
	TestTrue(TEXT("Inventory remains open after cancelling its modal"), Screen->IsActivated());
	if (FApp::CanEverRender())
	{
		FWidgetRenderer Renderer(false);
		auto* Target = FWidgetRenderer::CreateTargetFor(FVector2D(1280, 720), TF_Bilinear, false);
		FHittestGrid HitTest;
		const auto Draw = [&] { ++GFrameCounter; Renderer.DrawWindow(Target, HitTest, Window, 1.f, FVector2D(1280, 720), .016f); };
		Draw();
		auto* Controls = CastChecked<UPDStashPageTabsWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("StashTabs"))->GetObjectPropertyValue_InContainer(Screen));
		auto* Search = CastChecked<UEditableTextBox>(Controls->GetWidgetFromName(TEXT("SearchBox")));
		Search->SetUserFocus(C.Controller);
		TestTrue(TEXT("Shared text-entry detection sees a nested search field"), Screen->HasTextInputFocus());
		Slate->OnPreviewKeyDown(FGeometry(), FKeyEvent(EKeys::I, FModifierKeysState(), 0, false, 0, 0));
		Slate->OnKeyDown(FGeometry(), FKeyEvent(EKeys::Three, FModifierKeysState(), 0, false, 0, 0));
		TestTrue(TEXT("Typing inventory shortcuts cannot close the screen"), Screen->IsActivated());
		TestFalse(TEXT("Typing a number cannot start a quickslot request"), Model->IsRequestPending());
		Screen->ShowItemMenu(C.Seed.Inventory[0].Item, 0, false, FVector2D(350, 200)); Draw();
		auto* Menu = CastChecked<UPDItemActionMenuWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("ItemMenu"))->GetObjectPropertyValue_InContainer(Screen));
		Screen->SetUserFocus(C.Controller);
		TestFalse(TEXT("Focus really leaves the search field before popup cancellation"), Screen->HasTextInputFocus());
		Slate->OnPreviewKeyDown(FGeometry(), Escape);
		TestFalse(TEXT("Escape closes only the local context menu"), Menu->IsInViewport());
		TestTrue(TEXT("Closing a popup restores the original search field"), Search->HasUserFocus(C.Controller) || Search->HasUserFocusedDescendants(C.Controller));
		TestTrue(TEXT("Popup cancellation keeps the inventory open"), Screen->IsActivated());
	}
	auto* SettingsClass = LoadClass<UPDSettingsScreenWidget>(nullptr, TEXT("/Game/PADO/UI/Settings/WBP_Settings.WBP_Settings_C"));
	auto* Settings = CastChecked<UPDSettingsScreenWidget>(UI->PushWidgetToLayer(EPDUILayer::Menu, SettingsClass));
	auto* Dialogs = CastChecked<UCommonActivatableWidgetStack>(Settings->GetWidgetFromName(TEXT("Stack_Dialogs")));
	Dialogs->SetTransitionDuration(0.f);
	auto* Child = Dialogs->AddWidget<UPDConfirmDialogWidget>(ConfirmClass);
	FPDConfirmDialogArgs ChildArgs; ChildArgs.Body = FText::FromString(TEXT("Local modal")); ChildArgs.ConfirmText = FText::FromString(TEXT("OK")); Child->Setup(MoveTemp(ChildArgs));
	Settings->TakeWidget()->OnPreviewKeyDown(FGeometry(), Escape);
	TestFalse(TEXT("Settings closes its nested dialog first"), Child->IsActivated());
	TestTrue(TEXT("Settings survives cancellation of a nested dialog"), Settings->IsActivated());
	auto* CaptureClass = LoadClass<UPDKeyCaptureWidget>(nullptr, TEXT("/Game/PADO/UI/Settings/WBP_KeyCapture.WBP_KeyCapture_C"));
	auto* Capture = Dialogs->AddWidget<UPDKeyCaptureWidget>(CaptureClass);
	Settings->RequestBack();
	TestFalse(TEXT("Back can cancel a local key-capture modal"), Capture->IsActivated());
	TestTrue(TEXT("Cancelling key capture preserves settings"), Settings->IsActivated());
	return true;
}

struct FInventoryIntegrationNativeAccess : UPDInventoryScreenWidget { using UPDInventoryScreenWidget::NativeTick; };

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryMerchantOverlayTest, "PADO.UI.Inventory.Integration.MerchantOverlayAndBulkStore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryMerchantOverlayTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	C.Controller->PlayerInput = NewObject<UEnhancedPlayerInput>(C.Controller);
	C.Controller->InputComponent = NewObject<UEnhancedInputComponent>(C.Controller);
	auto* Body = PDCharacterTestUtils::SpawnPlayerCharacter(C.Instance->GetWorld());
	Body->SetPlayerState(C.State); Body->InitializeAbilitySystem(C.State->GetPDAbilitySystemComponent(), C.State);
	C.Controller->Possess(Body);
	auto* Station = C.Instance->GetWorld()->SpawnActor<APDStationGameState>();
	C.Instance->GetWorld()->SetGameState(Station);
	auto* Snapshot = FindFProperty<FStructProperty>(Station->GetClass(), TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
	Snapshot->Phase = EPDStationPhase::StationOpen;
	FPDStationParticipant Member; Member.PlayerState = C.State; Snapshot->Participants = {Member};
	auto* NPC = C.Instance->GetWorld()->SpawnActor<APDServiceNPC>();
	NPC->Tags.Add(TEXT("PD.Station.MenuService"));
	NPC->SetData(LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/NPC/DT_NPCs")), TEXT("NPC_Supplier"));
	auto* Viewport = C.Instance->GetWorldContext()->GameViewport.Get(); C.Local->ViewportClient = Viewport;
	const auto ViewportWidget = SNew(SViewport);
	TSharedPtr<FSceneViewport> Scene = Viewport->CreateViewport(ViewportWidget);
	Viewport->Viewport = Scene.Get(); Scene->SetInitialSize(FIntPoint(1280, 720));
	const auto Layers = SNew(SGameLayerManager).SceneViewport(Scene.Get()); Viewport->SetGameLayerManager(Layers);
	ViewportWidget->SetContent(Layers);
	const auto Window = SNew(SVirtualWindow).Size(FVector2D(1280, 720)); Window->SetContent(ViewportWidget);
	FSlateApplication::Get().RegisterVirtualWindow(Window);
	auto* UI = C.Local->GetSubsystem<UPDUISubsystem>(); UI->PlayerControllerChanged(C.Controller);
	ON_SCOPE_EXIT
	{
		UI->PlayerControllerChanged(nullptr);
		FSlateApplication::Get().UnregisterVirtualWindow(Window); Window->SetContent(SNullWidget::NullWidget);
		Viewport->SetGameLayerManager(nullptr); Viewport->Viewport = nullptr; Scene.Reset();
	};
	auto* Layout = UI->GetPrimaryLayout();
	if (!TestNotNull(TEXT("Actual authored layout"), Layout)) return false;
	for (auto Layer : {EPDUILayer::GameMenu, EPDUILayer::Menu, EPDUILayer::Overlay, EPDUILayer::Modal}) Layout->GetLayerStack(Layer)->SetTransitionDuration(0.f);
	auto* Service = C.Controller->FindComponentByClass<UPDServiceComponent>();
	if (!TestNotNull(TEXT("Station service component"), Service)) return false;
	FindFProperty<FBoolProperty>(C.Controller->GetClass(), TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(C.Controller, true);
	const auto SaleItemId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Basic"));
	const UDataTable* SaleItems = Service->GetServiceItems();
	if (!TestNotNull(TEXT("Station item prices"), SaleItems)) return false;
	int64 SalePrice = 0;
	for (const FName Name : SaleItems->GetRowNames())
	{
		const auto* Row = SaleItems->FindRow<FPDServiceItemData>(Name, TEXT("Inventory sale test"));
		if (Row && Row->ItemId == SaleItemId) { SalePrice = Row->SellPrice; break; }
	}
	if (!TestTrue(TEXT("The real ammunition item has a sale price"), SalePrice > 0)) return false;
	C.Inventory->SetCatalogOverride(UPDItemCatalogSubsystem::GetCatalog(C.Instance));
	for (auto* Entries : {&C.Seed.Inventory, &C.Seed.Stash, &C.Seed.SafePocket})
		for (auto& Entry : *Entries) Entry.Item = FPDItemInstance::MakeNew(SaleItemId, Entry.Item.Quantity);
	if (!TestTrue(TEXT("The real ammunition stacks are in the bag, stash and safe pocket"),
		C.Inventory->ServerApplySnapshot(C.Seed, C.Error))) return false;
	if (!TestTrue(TEXT("Station service progress is ready"), Service->SetDebugFakeCore(true))) return false;
	C.Commands->RequestOpenStationService(TEXT("NPC_Supplier"));
	auto* Merchant = Cast<UPDNPCTradeWidget>(Layout->GetLayerStack(EPDUILayer::Menu)->GetActiveWidget());
	if (!TestNotNull(TEXT("Real service endpoint opens merchant"), Merchant)) return false;
	TestEqual(TEXT("The station vendor starts in buy mode"), Merchant->ViewModel->Mode, EPDTradeMode::Buy);
	int32 Deactivations = 0; Merchant->OnDeactivated().AddLambda([&] { ++Deactivations; });
	ON_SCOPE_EXIT { Merchant->OnDeactivated().Clear(); };
	TestTrue(TEXT("Merchant opens temporary inventory"), UI->OpenInventoryFromStationService(*Merchant));
	auto* Inventory = Cast<UPDInventoryScreenWidget>(Layout->GetLayerStack(EPDUILayer::Overlay)->GetActiveWidget());
	if (!TestNotNull(TEXT("Inventory occupies the layer above merchant"), Inventory)) return false;
	TestTrue(TEXT("Merchant remains active beneath inventory"), Merchant->IsActivated());
	TestEqual(TEXT("Opening inventory never deactivates merchant"), Deactivations, 0);
	TestEqual(TEXT("Merchant instance is preserved"), Layout->GetLayerStack(EPDUILayer::Menu)->GetActiveWidget(), static_cast<UCommonActivatableWidget*>(Merchant));
	auto* Model = Inventory->GetInventoryViewModel(); Model->Advance(.016f);
	(Inventory->* &FInventoryIntegrationNativeAccess::NativeTick)(FGeometry::MakeRoot(FVector2D(1280,720),FSlateLayoutTransform()),.016f);
	TestTrue(TEXT("Station stash opens alongside the preserved merchant"), Model->IsStashOpen());
	TestEqual(TEXT("Opening stash preserves service endpoint"), C.Commands->GetOpenedService(), static_cast<AActor*>(NPC));
	Model->RequestSplit(C.Seed.Inventory[0].Item,0);
	auto* Quantity = Layout->GetLayerStack(EPDUILayer::Modal)->GetActiveWidget();
	if (!TestNotNull(TEXT("Quantity dialog is above overlay"),Quantity)) return false;
	Merchant->RequestBack();
	TestFalse(TEXT("Back closes quantity before inventory"),Quantity->IsActivated());
	TestTrue(TEXT("Quantity cancellation preserves both screens"),Inventory->IsActivated() && Merchant->IsActivated());
	// Press the authored sale buttons from actual bag and stash tiles while the NPC is underneath.
	auto* Requests = C.Local->GetSubsystem<UPDServiceRequestSubsystem>();
	if (!TestNotNull(TEXT("Local service requests"), Requests)) return false;
	FPDServiceResult SaleResult;
	const auto SaleListener = Requests->OnPresentationComplete.AddLambda([&SaleResult](const FPDServiceRequest&, const FPDServiceResult& Result)
	{
		SaleResult = Result;
	});
	ON_SCOPE_EXIT { Requests->OnPresentationComplete.Remove(SaleListener); };
	const int64 StartingMoney = Service->GetRuntimeState().Money;
	const FPointerEvent RightClick(0, FVector2D(800, 300), FVector2D(800, 300), {}, EKeys::RightMouseButton, 0.f, FModifierKeysState());
	for (const bool bStash : {false, true})
	{
		const auto& Entry = bStash ? C.Seed.Stash[0] : C.Seed.Inventory[0];
		const TCHAR* GridName = bStash ? TEXT("ExternalGrid") : TEXT("BagGrid");
		auto* Grid = CastChecked<UPDInventorySlotGridWidget>(FindFProperty<FObjectProperty>(Inventory->GetClass(), GridName)
			->GetObjectPropertyValue_InContainer(Inventory));
		auto* Cells = CastChecked<UCanvasPanel>(Grid->GetWidgetFromName(TEXT("Canvas_Items")));
		UPDInventoryItemWidget* Tile = nullptr;
		for (UWidget* Child : Cells->GetAllChildren())
		{
			auto* ItemTile = Cast<UPDInventoryItemWidget>(Child);
			if (ItemTile && ItemTile->GetItem().InstanceId == Entry.Item.InstanceId) { Tile = ItemTile; break; }
		}
		if (!TestNotNull(bStash ? TEXT("Real stash sale tile") : TEXT("Real bag sale tile"), Tile)) return false;
		TestTrue(TEXT("Right click opens the inventory item menu"), Tile->TakeWidget()->OnMouseButtonDown(FGeometry(), RightClick).IsEventHandled());
		auto* Menu = Cast<UPDItemActionMenuWidget>(FindFProperty<FObjectProperty>(Inventory->GetClass(), TEXT("ItemMenu"))
			->GetObjectPropertyValue_InContainer(Inventory));
		auto* Sell = Menu ? Cast<UButton>(Menu->GetWidgetFromName(TEXT("Button_Sell"))) : nullptr;
		if (!TestTrue(TEXT("The authored right-click sale action is enabled"), Sell && Sell->IsVisible() && Sell->GetIsEnabled())) return false;
		Sell->OnClicked.Broadcast();
		auto* SaleDialog = Cast<UPDQuantityDialogWidget>(Layout->GetLayerStack(EPDUILayer::Modal)->GetActiveWidget());
		auto* Confirm = SaleDialog ? Cast<UPDButtonBase>(SaleDialog->GetWidgetFromName(TEXT("Button_Confirm"))) : nullptr;
		if (!TestNotNull(TEXT("Right click sale opens the quantity confirmation"), Confirm)) return false;
		auto* Input = CastChecked<UEditableTextBox>(SaleDialog->GetWidgetFromName(TEXT("Input_Quantity")));
		Input->SetText(FText::AsNumber(2));
		SaleResult = FPDServiceResult();
		Confirm->OnClicked().Broadcast();
		if (!TestTrue(FString::Printf(TEXT("The service confirms the inventory sale [%s]"), *SaleResult.Error), SaleResult.IsSuccess())) return false;
		const auto& Source = bStash ? C.Inventory->GetStash() : C.Inventory->GetContainer();
		const auto* Remaining = Source.FindByInstanceId(Entry.Item.InstanceId);
		TestTrue(TEXT("The real service removes exactly the confirmed quantity"), Remaining && Remaining->Quantity == Entry.Item.Quantity - 2);
		TestFalse(TEXT("The sale request completed"), Requests->IsBusy());
		TestTrue(TEXT("Sale keeps the inventory and merchant open"), Inventory->IsActivated() && Merchant->IsActivated());
		TestTrue(TEXT("Sale keeps the same stash open"), Model->IsStashOpen());
		TestEqual(TEXT("Sale leaves the NPC on its purchase catalog"), Merchant->ViewModel->Mode, EPDTradeMode::Buy);
	}
	TestEqual(TEXT("Both sales credit the wallet"), Service->GetRuntimeState().Money, StartingMoney + SalePrice * 4);

	auto* Controls = CastChecked<UPDStashPageTabsWidget>(FindFProperty<FObjectProperty>(Inventory->GetClass(),TEXT("StashTabs"))->GetObjectPropertyValue_InContainer(Inventory));
	auto* Bulk = Cast<UPDButtonBase>(Controls->GetWidgetFromName(TEXT("StoreAllButton")));
	if (!TestNotNull(TEXT("Fast store is authored on stash controls"),Bulk)) return false;
	TestTrue(TEXT("Fast store is available for an open stash and nonempty bag"),Bulk->IsVisible() && Bulk->GetIsEnabled());
	TestTrue(TEXT("Merchant inventory overlay renders"),PDInventoryControlsTests::Capture(Layers,TEXT("Merchant-InventoryOverlay.png"),FVector2D(1280,720),.016f));
	Bulk->OnClicked().Broadcast();
	TestTrue(TEXT("Actual fast-store button empties eligible bag stacks"),C.Inventory->GetContainer().IsEmpty());
	TestEqual(TEXT("Fast store conserves bag plus stash amount"), C.Inventory->CountInStash(SaleItemId), 18);
	TestEqual(TEXT("Fast store preserves protected pocket"), C.Inventory->GetSafePocket().CountByItemId(SaleItemId), 6);
	(Inventory->* &FInventoryIntegrationNativeAccess::NativeTick)(FGeometry(),.016f);
	TestFalse(TEXT("Empty bag disables repeat bulk submission"),Bulk->GetIsEnabled());
	Inventory->RequestBack();
	TestFalse(TEXT("Back closes inventory"),Inventory->IsActivated());
	TestTrue(TEXT("Merchant remains active after inventory closes"),Merchant->IsActivated());
	TestEqual(TEXT("Merchant was never closed or recreated"),Deactivations,0);
	TestEqual(TEXT("Merchant remains on the purchase catalog"), Merchant->ViewModel->Mode, EPDTradeMode::Buy);
	TestEqual(TEXT("Closing inventory preserves service session"),C.Commands->GetOpenedService(),static_cast<AActor*>(NPC));
	TestNull(TEXT("Inventory releases only stash access"),C.Commands->GetOpenedStashAccess());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryClickRulesTest, "PADO.UI.Inventory.Integration.ClickRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDInventoryClickRulesTest::RunTest(const FString&)
{
	using namespace PDInventoryViewModelTests;
	FContext C;
	C.Local->ViewportClient=C.Instance->GetWorldContext()->GameViewport;
	auto* Viewport=C.Local->ViewportClient.Get();
	const auto ViewportWidget=SNew(SViewport);
	TSharedPtr<FSceneViewport> Scene=Viewport->CreateViewport(ViewportWidget);
	Viewport->Viewport=Scene.Get();Scene->SetInitialSize(FIntPoint(1280,720));
	const auto Layers=SNew(SGameLayerManager).SceneViewport(Scene.Get());Viewport->SetGameLayerManager(Layers);
	ON_SCOPE_EXIT {Viewport->SetGameLayerManager(nullptr);Viewport->Viewport=nullptr;Scene.Reset();};
	auto* Catalog = UPDItemCatalogSubsystem::GetCatalog(C.Instance);
	auto* Weapon = LoadObject<UPDItemDefinition>(nullptr,TEXT("/Game/PADO/Item/Definition/DA_Item_AssaultRifle"));
	if (!TestNotNull(TEXT("Actual catalog"),Catalog) || !TestNotNull(TEXT("Weapon definition"),Weapon)) return false;
	C.Inventory->SetCatalogOverride(Catalog);
	const auto Item = FPDItemInstance::MakeNew(Weapon->ItemId,1);
	FPDPersonalItemSnapshot Seed;FPDItemContainerEntry Entry;Entry.SlotIndex=0;Entry.Item=Item;Seed.Inventory={Entry};
	TestTrue(TEXT("Weapon bag restored"),C.Inventory->ServerApplySnapshot(Seed,C.Error));
	auto* Screen = CreateWidget<UPDInventoryScreenWidget>(C.Controller,GetDefault<UPDInventoryUISettings>()->InventoryScreenClass.LoadSynchronous());
	const auto Slate=Screen->TakeWidget();Screen->AddToPlayerScreen();Screen->ActivateWidget();
	auto* Model=Screen->GetInventoryViewModel();
	ON_SCOPE_EXIT {FPDInventoryViewModelTestAccess::SetSender(*Model,nullptr);Screen->DeactivateWidget();Screen->RemoveFromParent();};
	int32 Requests=0;FPDInventoryCommand Last;
	FPDInventoryViewModelTestAccess::SetSender(*Model,[&](const FPDInventoryCommand& Command)
	{
		Last=Command;
		auto* Container = C.Commands->GetOpenedContainer();
		auto Result = Container && UPDInventoryComponent::IsContainerCommand(Command.Type)
			? C.Inventory->ServerExecuteContainerCommand(Command, *Container)
			: UPDInventoryComponent::IsStashCommand(Command.Type) ? C.Inventory->ServerExecuteStashCommand(Command)
			: C.Inventory->ServerExecuteCommand(Command);
		Result.RequestId=++Requests;C.Commands->OnCommandCompleted.Broadcast(Result);return Requests;
	});
	const auto Tile=[&](const FGuid& Id) -> UPDInventoryItemWidget*
	{
		auto* Grid=CastChecked<UPDInventorySlotGridWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(),TEXT("BagGrid"))->GetObjectPropertyValue_InContainer(Screen));
		for(auto* Child:CastChecked<UCanvasPanel>(Grid->GetWidgetFromName(TEXT("Canvas_Items")))->GetAllChildren())
			if(auto* ItemTile=Cast<UPDInventoryItemWidget>(Child);ItemTile && ItemTile->GetItem().InstanceId==Id)return ItemTile;
		return nullptr;
	};
	const FPointerEvent Click(0,FVector2D::ZeroVector,FVector2D::ZeroVector,TSet<FKey>(),EKeys::LeftMouseButton,0.f,FModifierKeysState());
	const FPointerEvent CtrlClick(0,FVector2D::ZeroVector,FVector2D::ZeroVector,TSet<FKey>(),EKeys::LeftMouseButton,0.f,FModifierKeysState(false,false,true,false,false,false,false,false,false));
	const FGeometry ItemGeometry = FGeometry::MakeRoot(FVector2D(80, 80), FSlateLayoutTransform());
	const FVector2D Inside(10, 10), Outside(100, 100);
	const FModifierKeysState Shift(true, false, false, false, false, false, false, false, false);
	const FPointerEvent ShiftClick(0, Inside, Inside, TSet<FKey>(), EKeys::LeftMouseButton, 0.f, Shift);
	const FPointerEvent OutsideRelease(0, Outside, Inside, TSet<FKey>(), EKeys::LeftMouseButton, 0.f, Shift);
	TestFalse(TEXT("Plain raid-style inventory leaves external side empty"),Model->ViewData.bShowExternal);
	TestEqual(TEXT("Empty external side reserves its layout space"),Screen->GetWidgetFromName(TEXT("InventoryStashPanel"))->GetVisibility(),ESlateVisibility::Hidden);
	TestTrue(TEXT("Plain inventory renders with the external side empty"),PDInventoryControlsTests::Capture(Layers,TEXT("Raid-InventoryOnly.png"),FVector2D(1280,720),.016f));
	auto* World = C.Instance->GetWorld();
	auto* Body = World->SpawnActor<ATPSCharacterBase>();
	Body->SetPlayerState(C.State);
	Body->InitializeAbilitySystem(C.State->GetPDAbilitySystemComponent(), C.State);
	C.Controller->SetPawn(Body);
	Body->Controller = C.Controller;
	auto* Station = World->SpawnActor<APDStationGameState>();
	auto* StationSnapshot = FindFProperty<FStructProperty>(Station->GetClass(), TEXT("Snapshot"))
		->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
	StationSnapshot->Phase = EPDStationPhase::StationOpen;
	StationSnapshot->Participants.AddDefaulted_GetRef().PlayerState = C.State;
	auto* Trash = Station->GetStationTrash();
	Trash->SetCatalogOverride(Catalog);
	auto* LootOwner = World->SpawnActor<AActor>();
	auto* Loot = NewObject<UPDLootContainerComponent>(LootOwner);
	Loot->SetRollLootAtBeginPlay(false);
	Loot->RegisterComponent();
	Loot->SetCatalogOverride(Catalog);
	auto* OpenedContainer = FindFProperty<FObjectProperty>(C.Commands->GetClass(), TEXT("OpenedContainer"));

	const auto At = [](int32 SlotIndex, const FPDItemInstance& Stack)
	{
		FPDItemContainerEntry Result;
		Result.SlotIndex = SlotIndex;
		Result.Item = Stack;
		return Result;
	};
	FPDPersonalItemSnapshot FullWeaponSlots = Seed;
	FullWeaponSlots.Equipment = {At(0, FPDItemInstance::MakeNew(Weapon->ItemId, 1)), At(1, FPDItemInstance::MakeNew(Weapon->ItemId, 1))};
	const TPair<FGameplayTag, int32> EquipmentCases[] = {
		{Weapon->ItemId, 0},
		{FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Equipment.Helmet.Basic")), 2},
		{FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Equipment.Vest.Basic")), 3},
		{FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Equipment.Backpack.Basic")), 4}
	};
	for (const TCHAR* Surface : {TEXT("Inventory"), TEXT("Loot"), TEXT("Trash"), TEXT("Stash")})
	{
		C.Commands->CloseInventoryStorage();
		const bool bTrash = FCString::Strcmp(Surface, TEXT("Trash")) == 0;
		const bool bStash = FCString::Strcmp(Surface, TEXT("Stash")) == 0;
		const bool bLoot = FCString::Strcmp(Surface, TEXT("Loot")) == 0;
		World->SetGameState(bTrash ? Station : nullptr);
		UPDLootContainerComponent* Container = bTrash ? Trash : bLoot ? Loot : nullptr;
		if (bTrash) C.Commands->RequestOpenStationTrash();
		if (bLoot)
		{
			OpenedContainer->SetObjectPropertyValue_InContainer(C.Commands, Container);
			C.Commands->OnOpenedContainerChanged.Broadcast();
		}
		if (bStash) C.OpenStash();
		if (!TestTrue(FString::Printf(TEXT("%s has the expected external endpoint"), Surface),
			C.Commands->GetOpenedContainer() == Container && C.Commands->IsStashOpen() == bStash)) return false;

		for (const auto& [ItemId, SlotIndex] : EquipmentCases)
		{
			const auto Incoming = FPDItemInstance::MakeNew(ItemId, 1);
			for (const bool bSlotsOccupied : {false, true})
			{
				for (const bool bDoubleClick : {false, true})
				{
					const FString Case = FString::Printf(TEXT("%s / %s / %s / %s"), Surface, *ItemId.ToString(),
						bDoubleClick ? TEXT("double click") : TEXT("Shift click"), bSlotsOccupied ? TEXT("occupied") : TEXT("empty"));
					FPDPersonalItemSnapshot Snapshot;
					Snapshot.Inventory = {At(0, Incoming)};
					if (bSlotsOccupied)
						Snapshot.Equipment = SlotIndex == 0 ? FullWeaponSlots.Equipment
							: TArray<FPDItemContainerEntry>{At(SlotIndex, FPDItemInstance::MakeNew(ItemId, 1))};
					if (Container) Container->ServerCommitContainer(FPDItemContainer(100, FPDItemContainer::UnlimitedWeight));
					if (!TestTrue(Case + TEXT(" source restored"), C.Inventory->ServerApplySnapshot(Snapshot, C.Error))) return false;
					const FText Hint = Model->GetQuickTransferHint(Incoming, EPDInventoryLocation::Inventory);
					if (!bSlotsOccupied)
						TestTrue(Case + TEXT(" hint names the compatible slot"), Hint.ToString().Contains(PDInventoryUI::GetEquipmentSlotLabel(SlotIndex).ToString()));
					else if (bStash || Container)
						TestTrue(Case + TEXT(" hint names the open storage"), Hint.ToString().Contains(Model->ViewData.ExternalTitle.ToString()));
					auto* Current = Tile(Incoming.InstanceId);
					if (!TestNotNull(Case + TEXT(" real bag tile"), Current)) return false;
					const auto ItemSlate = Current->TakeWidget();
					const int32 Before = Requests;
					if (bDoubleClick)
					{
						ItemSlate->OnMouseButtonDown(ItemGeometry, Click);
						ItemSlate->OnMouseButtonUp(ItemGeometry, Click);
						TestEqual(Case + TEXT(" first click only selects"), Requests, Before);
						TestTrue(Case + TEXT(" first click records the item"), Model->IsItemSelected(Incoming, 0));
						ItemSlate->OnMouseButtonDoubleClick(ItemGeometry, Click);
					}
					else ItemSlate->OnMouseButtonDown(ItemGeometry, ShiftClick);
					TestEqual(Case + TEXT(" press still allows dragging"), Requests, Before);
					ItemSlate->OnMouseButtonUp(ItemGeometry, bDoubleClick ? Click : ShiftClick);

					if (!bSlotsOccupied)
					{
						TestEqual(Case + TEXT(" submits one equip"), Requests, Before + 1);
						TestEqual(Case + TEXT(" equips first"), Last.Type, EPDInventoryCommandType::Equip);
						TestEqual(Case + TEXT(" targets the compatible slot"), Last.TargetSlot, SlotIndex);
						TestFalse(Case + TEXT(" cannot swap"), Last.bAllowEquipmentSwap);
						TestNotNull(Case + TEXT(" equipped item"), C.Inventory->GetEquipment().FindByInstanceId(Incoming.InstanceId));
					}
					else if (bStash || Container)
					{
						TestEqual(Case + TEXT(" submits one storage transfer"), Requests, Before + 1);
						TestEqual(Case + TEXT(" keeps the existing storage route"), Last.Type,
							bStash ? EPDInventoryCommandType::PutIntoStash : EPDInventoryCommandType::PutIntoContainer);
						const auto& Storage = bStash ? C.Inventory->GetStash() : Container->GetContainer();
						TestNotNull(Case + TEXT(" destination contains the item"), Storage.FindByInstanceId(Incoming.InstanceId));
						TestNotNull(Case + TEXT(" occupied equipment stays worn"),
							C.Inventory->GetEquipment().FindByInstanceId(Snapshot.Equipment[0].Item.InstanceId));
					}
					else
					{
						TestEqual(Case + TEXT(" sends no command without a destination"), Requests, Before);
						TestNotNull(Case + TEXT(" stays in the bag"), C.Inventory->GetContainer().FindByInstanceId(Incoming.InstanceId));
					}
				}
			}
		}
	}
	FPDPersonalItemSnapshot StashedWeapon;
	StashedWeapon.Stash = {Entry};
	if (!TestTrue(TEXT("Restore a stash weapon for the incoming shortcut"), C.Inventory->ServerApplySnapshot(StashedWeapon, C.Error))) return false;
	auto* External = CastChecked<UPDInventorySlotGridWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("ExternalGrid"))->GetObjectPropertyValue_InContainer(Screen));
	const auto FindExternalTile = [&](const FGuid& Id) -> UPDInventoryItemWidget*
	{
		for (auto* Child : CastChecked<UCanvasPanel>(External->GetWidgetFromName(TEXT("Canvas_Items")))->GetAllChildren())
			if (auto* ItemTile = Cast<UPDInventoryItemWidget>(Child); ItemTile && ItemTile->GetItem().InstanceId == Id) return ItemTile;
		return nullptr;
	};
	auto* Stashed = FindExternalTile(Item.InstanceId);
	if (!TestNotNull(TEXT("The stashed weapon has an external tile"), Stashed)) return false;
	const auto StashSlate = Stashed->TakeWidget();
	const int32 BeforeUnmatched = Requests;
	StashSlate->OnMouseButtonDoubleClick(ItemGeometry, Click);
	TestEqual(TEXT("A double event on a different item only selects it"), Requests, BeforeUnmatched);
	StashSlate->OnMouseButtonDown(ItemGeometry, ShiftClick);
	StashSlate->OnMouseButtonUp(ItemGeometry, ShiftClick);
	TestEqual(TEXT("Shift click takes the stashed weapon directly to equipment"), Last.Type, EPDInventoryCommandType::TakeFromStashToEquipment);
	TestNotNull(TEXT("Shift click equips the external weapon"), C.Inventory->GetEquipment().FindByInstanceId(Item.InstanceId));

	auto* Equipment = CastChecked<UPDEquipmentPanelWidget>(Screen->GetWidgetFromName(TEXT("Widget_EquipmentPanel")));
	const auto EquippedSlate = CastChecked<UUserWidget>(Equipment->GetWidgetFromName(TEXT("Slot_PrimaryWeapon")))->TakeWidget();
	EquippedSlate->OnMouseButtonDown(ItemGeometry, ShiftClick);
	EquippedSlate->OnMouseButtonUp(ItemGeometry, ShiftClick);
	TestEqual(TEXT("Shift click transfers the equipped weapon to the open stash"), Last.Type, EPDInventoryCommandType::PutEquipmentIntoStash);
	TestNotNull(TEXT("Equipped weapon reaches stash"), C.Inventory->GetStash().FindByInstanceId(Item.InstanceId));

	TestTrue(TEXT("Restore with occupied slots for bag transfer"),C.Inventory->ServerApplySnapshot(FullWeaponSlots,C.Error));
	auto* BagItem = Tile(Item.InstanceId);
	if (!TestNotNull(TEXT("Bag tile restored"), BagItem)) return false;
	const auto BagSlate = BagItem->TakeWidget();
	const int32 BeforeTransfer = Requests;
	BagSlate->OnMouseButtonDown(ItemGeometry, CtrlClick);
	BagSlate->OnMouseButtonDoubleClick(ItemGeometry, CtrlClick);
	TestEqual(TEXT("Ctrl no longer triggers transfer or double-click action"), Requests, BeforeTransfer);
	BagSlate->OnMouseButtonDown(ItemGeometry, ShiftClick);
	BagSlate->OnMouseButtonUp(ItemGeometry, OutsideRelease);
	TestEqual(TEXT("Releasing outside the tile cancels the click"), Requests, BeforeTransfer);
	const auto Press = BagSlate->OnMouseButtonDown(ItemGeometry, ShiftClick);
	TestTrue(TEXT("Shift press allows Slate drag detection"), Press.GetDetectDragRequest() == BagSlate);
	TestEqual(TEXT("Shift press alone does not transfer"), Requests, BeforeTransfer);
	BagSlate->OnMouseButtonUp(ItemGeometry, ShiftClick);
	TestEqual(TEXT("Shift click explicitly transfers to stash"),Last.Type,EPDInventoryCommandType::PutIntoStash);
	TestNotNull(TEXT("Shift click reaches stash"),C.Inventory->GetStash().FindByInstanceId(Item.InstanceId));
	TestNotNull(TEXT("Fast transfer preserves the worn weapon"),
		C.Inventory->GetEquipment().FindByInstanceId(FullWeaponSlots.Equipment[0].Item.InstanceId));

	FPDPersonalItemSnapshot IncomingSnapshot;
	auto Secondary = FPDItemInstance::MakeNew(Weapon->ItemId, 1);
	FPDItemContainerEntry PrimaryEntry;
	PrimaryEntry.SlotIndex = 0;
	PrimaryEntry.Item = FPDItemInstance::MakeNew(Weapon->ItemId, 1);
	FPDItemContainerEntry SecondaryEntry;
	SecondaryEntry.SlotIndex = 1;
	SecondaryEntry.Item = Secondary;
	IncomingSnapshot.Equipment = {PrimaryEntry};
	IncomingSnapshot.Stash = {Entry};
	if (!TestTrue(TEXT("Weapon and one equipped gun restored"), C.Inventory->ServerApplySnapshot(IncomingSnapshot, C.Error))) return false;
	auto* ExternalWeapon = FindExternalTile(Item.InstanceId);
	if (!TestNotNull(TEXT("Actual external weapon tile"), ExternalWeapon)) return false;
	Screen->ShowTooltip(Item, EPDInventoryLocation::Stash);
	auto* Tooltip = CastChecked<UPDItemTooltipWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("Tooltip"))->GetObjectPropertyValue_InContainer(Screen));
	auto* Hint = CastChecked<UTextBlock>(Tooltip->GetWidgetFromName(TEXT("TooltipHintLabel")));
	TestTrue(TEXT("Compact hint shows the free secondary weapon slot"),
		Hint->GetText().ToString().Contains(PDInventoryUI::GetText(TEXT("Equipment.Secondary")).ToString()));
	IncomingSnapshot.Equipment.Add(SecondaryEntry);
	if (!TestTrue(TEXT("Both weapon slots fill while hovering the same item"), C.Inventory->ServerApplySnapshot(IncomingSnapshot, C.Error))) return false;
	TestEqual(TEXT("Existing hover hint updates to bag when both slots fill"), Hint->GetText().ToString(), FString(TEXT("빠른 이동 · 가방")));
	const auto ExternalSlate = ExternalWeapon->TakeWidget();
	ExternalSlate->OnMouseButtonDown(ItemGeometry, Click);
	ExternalSlate->OnMouseButtonDoubleClick(ItemGeometry, Click);
	ExternalSlate->OnMouseButtonUp(ItemGeometry, Click);
	TestEqual(TEXT("Double click falls back to bag when the weapon slots are occupied"), Last.Type, EPDInventoryCommandType::TakeFromStash);
	TestNotNull(TEXT("The incoming weapon reaches the bag"), C.Inventory->GetContainer().FindByInstanceId(Item.InstanceId));
	TestNotNull(TEXT("Both equipped weapons stay in place"), C.Inventory->GetEquipment().FindByInstanceId(Secondary.InstanceId));
	TestNotNull(TEXT("The primary weapon stays equipped"), C.Inventory->GetEquipment().FindByInstanceId(PrimaryEntry.Item.InstanceId));

	Seed.SafePocket = {FPDItemContainerEntry()};
	Seed.SafePocket[0].SlotIndex = 0;
	Seed.SafePocket[0].Item = FPDItemInstance::MakeNew(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Basic")), 5);
	if (!TestTrue(TEXT("Safe pocket stack restored"), C.Inventory->ServerApplySnapshot(Seed, C.Error))) return false;
	auto* Pocket = CastChecked<UPDInventorySlotGridWidget>(FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("SafePocketGrid"))->GetObjectPropertyValue_InContainer(Screen));
	auto* PocketCanvas = CastChecked<UCanvasPanel>(Pocket->GetWidgetFromName(TEXT("Canvas_Items")));
	UPDInventoryItemWidget* PocketItem = nullptr;
	for (auto* Child : PocketCanvas->GetAllChildren())
		if (auto* Candidate = Cast<UPDInventoryItemWidget>(Child)) PocketItem = Candidate;
	if (!TestNotNull(TEXT("Actual safe pocket tile"), PocketItem)) return false;
	const auto PocketSlate = PocketItem->TakeWidget();
	Model->OnQuantityRequested.RemoveAll(Screen); // Assert the real quantity prompt data.
	PocketSlate->OnMouseButtonDown(ItemGeometry, ShiftClick);
	// Start a drag through the same Slate handler that consumes DetectDrag.
	const auto Drag = PocketSlate->OnDragDetected(ItemGeometry, ShiftClick);
	if (!TestTrue(TEXT("Shift drag starts a real drag"), Drag.GetDragDropContent().IsValid())) return false;
	auto* Operation = CastChecked<UPDInventoryDragDropOperation>(StaticCastSharedPtr<FUMGDragDropOp>(Drag.GetDragDropContent())->GetOperation());
	TestTrue(TEXT("Shift drag keeps the quantity request"), Operation->bChooseQuantity);
	const int32 BeforeDrop = Requests;
	PocketSlate->OnMouseButtonUp(ItemGeometry, ShiftClick);
	TestEqual(TEXT("Drag does not also trigger the Shift click"), Requests, BeforeDrop);
	TestTrue(TEXT("Dropping the safe pocket stack opens the quantity picker"), Screen->DropOnInventorySlot(*Operation, 1, false));
	TestEqual(TEXT("Safe pocket quantity picker shows full stack count"), Model->QuantityRequest.MaxQuantity, 5);
	return true;
}

#endif
