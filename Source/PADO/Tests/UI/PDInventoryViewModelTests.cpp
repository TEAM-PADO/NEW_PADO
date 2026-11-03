// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Components/CanvasPanel.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "ICommonInputModule.h"
#include "CommonInputSettings.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/Stash/PDStashAccessComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDStashPageTabsWidget.h"
#include "UI/Inventory/ViewModel/PDInventoryViewModel.h"
#include "UI/PDUISubsystem.h"
#include "MVVMSubsystem.h"
#include "View/MVVMView.h"
#include "UObject/UnrealType.h"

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
	C.Model->SetStashPage(1);
	TestTrue(TEXT("Main stash state is prepared without a widget"), C.Model->ViewData.bStashOpen && C.Model->ViewData.bShowExternal);
	TestEqual(TEXT("The second page is selected"), C.Model->ViewData.StashPage, 1);
	int32 ExternalChanges = 0, FullChanges = 0;
	C.Model->OnDataChanged.AddLambda([&](bool ExternalOnly) { if (ExternalOnly) ++ExternalChanges; else ++FullChanges; });
	C.Model->SetStashSearch(FText::FromString(TEXT("Material")));
	TestTrue(TEXT("Search is model state"), C.Model->ViewData.bSearching);
	TestEqual(TEXT("Search preserves the source slot"), C.Model->ViewData.External.Items[0].SlotIndex, 83);
	TestEqual(TEXT("Search packs the result independently"), C.Model->ViewData.External.Items[0].DisplayIndex, 0);
	TestFalse(TEXT("Page hotkeys cannot navigate during search"), C.Model->MoveStashPage(1));
	TestEqual(TEXT("Searching refreshes only external content"), FullChanges, 0);
	C.Model->SetStashSearch(FText::GetEmpty());
	TestEqual(TEXT("Clearing search restores the prior page"), C.Model->ViewData.StashPage, 1);
	TestTrue(TEXT("The page range restores its real offset"), C.Model->ViewData.External.FirstSlot > 0);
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

#endif
