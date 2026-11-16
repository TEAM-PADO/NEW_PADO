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
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/Stash/PDStashAccessComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Catalog/PDItemCatalogSubsystem.h"
#include "Item/Definition/PDItemDefinition.h"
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
#include "Components/Button.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "Widgets/SOverlay.h"
#include "Materials/MaterialInstanceDynamic.h"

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
	TestEqual(TEXT("Legacy page selection cannot hide items"), C.Model->ViewData.StashPage, 0);
	TestEqual(TEXT("All stash capacity is projected"), C.Model->ViewData.External.SlotCount, C.Inventory->GetStashSlotCapacity());
	TestTrue(TEXT("A stack beyond the old first page is visible without searching"), C.Model->ViewData.External.Items.ContainsByPredicate([](const auto& Row) { return Row.SlotIndex == 83 && Row.DisplayIndex == 83; }));
	int32 ExternalChanges = 0, FullChanges = 0;
	C.Model->OnDataChanged.AddLambda([&](bool ExternalOnly) { if (ExternalOnly) ++ExternalChanges; else ++FullChanges; });
	C.Model->SetStashSearch(FText::FromString(TEXT("Material")));
	TestTrue(TEXT("Search is model state"), C.Model->ViewData.bSearching);
	TestEqual(TEXT("Search preserves the source slot"), C.Model->ViewData.External.Items[0].SlotIndex, 83);
	TestEqual(TEXT("Search packs the result independently"), C.Model->ViewData.External.Items[0].DisplayIndex, 0);
	TestFalse(TEXT("Page hotkeys cannot navigate during search"), C.Model->MoveStashPage(1));
	TestEqual(TEXT("Searching refreshes only external content"), FullChanges, 0);
	C.Model->SetStashSearch(FText::GetEmpty());
	TestEqual(TEXT("Clearing search retains the full surface"), C.Model->ViewData.StashPage, 0);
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
	auto* SummaryName = Cast<UTextBlock>(Screen->GetWidgetFromName(TEXT("Text_SelectedName")));
	if (!TestNotNull(TEXT("The selected-item information anchor exists"), SummaryName)) return false;
	TestEqual(TEXT("The information anchor follows real selection"), SummaryName->GetText().ToString(), Definitions[5]->DisplayName.ToString());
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
	if(!PDInventoryUI::GetPresentation(Tile).bShowItemHoverOutline)
		TestTrue(TEXT("Exterior hover does not add a second static stroke"),CastChecked<UBorder>(Tile->GetWidgetFromName(TEXT("Border_Background")))->Background==RestingTileBrush);
	Tile->AccentMotion.Advance(*Tile, .05f);
	TestTrue(TEXT("Hover fades in between zero and full focus"), Tile->AccentMotion.Level > 0.f && Tile->AccentMotion.Level < 1.f);
	TestEqual(TEXT("The effect cannot intercept pointer input"), FX->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestNotNull(TEXT("The effect owns a per-tile dynamic material"), FX->GetDynamicMaterial());
	Tile->SetSelected(true);
	Tile->AccentMotion.Advance(*Tile, .08f);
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
    TestTrue(TEXT("Waiting loot stays blank until searched"), CastChecked<UTextBlock>(FindTile(Grenade)->GetWidgetFromName(TEXT("Text_Unidentified")))->GetText().IsEmpty());
    int32 Notifications = 0;
    Model->OnContainerItemRevealed.AddLambda([&Notifications](const auto&, bool) { ++Notifications; });
    Container->ServerRevealItemKindFor(C.State, Heal);
    TestEqual(TEXT("The existing reveal notification fires once"), Notifications, 1);
    if (!TestTrue(TEXT("Screen queues discovery from the existing notification"), Grid->DiscoveryStarts.Contains(Id))) return false;
    const double OriginalStart = Grid->DiscoveryStarts[Id] = FPlatformTime::Seconds() - .2;
    Model->Refresh(true);
    auto* Revealed = FindTile(Heal);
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
	// Dispatch the real tile double-click handler without a mouse-leave event.
	auto* QuickMoveTile = FindTile(Known);
	if (!TestNotNull(TEXT("Known loot is available for stationary-pointer quick move"), QuickMoveTile)) return false;
	const FPDItemInstance MovingItem = QuickMoveTile->GetItem();
	Screen->ShowTooltip(MovingItem);
	auto* TooltipProperty = FindFProperty<FObjectProperty>(Screen->GetClass(), TEXT("Tooltip"));
	auto* ActiveTooltip = Cast<UPDItemTooltipWidget>(TooltipProperty->GetObjectPropertyValue_InContainer(Screen));
	if (!TestNotNull(TEXT("Hover card exists before moving"), ActiveTooltip)) return false;
	TestEqual(TEXT("Hover card is visible before moving"), ActiveTooltip->GetVisibility(), ESlateVisibility::HitTestInvisible);
	const FPointerEvent DoubleClick(0, FVector2D::ZeroVector, FVector2D::ZeroVector,
		TSet<FKey>(), EKeys::LeftMouseButton, 0.f, FModifierKeysState());
	TestTrue(TEXT("The real double-click handler consumes quick move"), QuickMoveTile->NativeOnMouseButtonDoubleClick(FGeometry(), DoubleClick).IsEventHandled());
	TestEqual(TEXT("Quick move clears the tooltip without mouse leave"), ActiveTooltip->GetVisibility(), ESlateVisibility::Collapsed);
    Model->OnContainerItemRevealed.Clear(); Screen->DeactivateWidget();
    return true;
}

#endif
