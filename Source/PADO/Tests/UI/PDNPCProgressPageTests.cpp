#if WITH_DEV_AUTOMATION_TESTS
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Components/SceneComponent.h"
#include "Components/TextBlock.h"
#include "Components/EditableTextBox.h"
#include "Components/SizeBox.h"
#include "Components/Overlay.h"
#include "Components/Spacer.h"
#include "Components/ScrollBox.h"
#include "Components/WidgetSwitcher.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Character/PDPlayerController.h"
#include "NPC/PDServiceNPC.h"
#include "UI/NPC/PDNPCButtonStyle.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceItemData.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Core/Station/PDStationGameState.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UI/PDUISettings.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/NPC/Widget/PDResearchStageButton.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/BackgroundBlur.h"
#include "Components/Border.h"
#include "Widgets/Images/SImage.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Colors/SColorBlock.h"
#include "UI/Journal/PDQuestPresentation.h"
#include "NPC/Service/PDQuestEvaluation.h"

namespace PDInventoryControlsTests { bool Capture(const TSharedRef<SWidget>& Slate,const TCHAR* Name,FVector2D Size); }
#include "Components/VerticalBox.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "UObject/UnrealType.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SVirtualWindow.h"
#include "Widgets/SNullWidget.h"
#include "Layout/WidgetPath.h"

namespace
{
	void GatherNPCWidgets(UUserWidget* View, TArray<UWidget*>& Out)
	{
		if (!View || !View->WidgetTree) return;
		TArray<UWidget*> Local; View->WidgetTree->GetAllWidgets(Local);
		for (UWidget* Widget : Local)
		{
			if (Out.Contains(Widget)) continue;
			Out.Add(Widget);
			if (auto* Nested = Cast<UUserWidget>(Widget)) GatherNPCWidgets(Nested, Out);
		}
	}
	UWidget* FindNPCWidget(UUserWidget* View, FName Name)
	{
		TArray<UWidget*> All; GatherNPCWidgets(View, All);
		for (UWidget* Widget : All) if (Widget->GetFName() == Name) return Widget;
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCProgressPageTest, "PADO.UI.NPC.ProgressPage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDNPCProgressPageTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	UPDNPCTradeWidget* Screen = nullptr;
	ON_SCOPE_EXIT
	{
		if (Screen) { Screen->RemoveFromRoot(); }
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
	};
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	FString Error;
	ULocalPlayer* Player = Instance->CreateLocalPlayer(0, Error, false);
	if (!TestNotNull(TEXT("Local player"), Player)) return false;
	Player->ViewportClient = nullptr;
	World->InitializeActorsForPlay(FURL());
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	Controller->Player = Player;
	Player->PlayerController = Controller;
	Controller->SetAsLocalPlayerController();
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	Controller->PlayerState = Body->GetPlayerState();
	Controller->SetPawn(Body);
	APDStationGameState* Station = World->SpawnActor<APDStationGameState>();
	World->SetGameState(Station);
	FPDStationSnapshot* Snapshot = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
	Snapshot->Participants.AddDefaulted_GetRef().PlayerState = Controller->PlayerState;
	FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(), TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(Controller, true);
	APDServiceNPC* NPC = World->SpawnActor<APDServiceNPC>(FVector(100, 0, 0), FRotator::ZeroRotator);
	const UDataTable* NPCs = GetDefault<UPDUISettings>()->LoadNPCDataTable();
	NPC->SetData(NPCs, TEXT("NPC_Blacksmith"));
	TestTrue(TEXT("Real NPC session opens"), Controller->GetInventoryCommandComponent()->ServerOpenService(NPC));
	UClass* StationClass = UPDNPCTradeWidget::LoadStationScreenClass();
	if (!TestNotNull(TEXT("Production station screen class"), StationClass)) return false;
	Screen = CreateWidget<UPDNPCTradeWidget>(Controller, StationClass);
	Screen->AddToRoot();
	// This offscreen fixture has no Slate input user; back-key routing is covered by the live screen tests.
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(), TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Screen, false);
	const TSharedRef<SWidget> Slate = Screen->TakeWidget();
	// 대화 카메라는 접근 위치가 바뀌어도 NPC 기준점에 고정된다.
	if (!Controller->PlayerCameraManager) Controller->SpawnPlayerCameraManager();
	Controller->SetViewTarget(Body);
	const FVector OriginalBodyLocation = Body->GetActorLocation();
	Screen->ActivateWidget();
	Screen->BindNPCService(*NPC);
	ACameraActor* FirstCamera = Cast<ACameraActor>(Controller->GetViewTarget());
	if (TestNotNull(TEXT("Opening NPC starts a local camera transition"), FirstCamera))
	{
		TestTrue(TEXT("Camera uses NPC's configured anchor"), FirstCamera->GetActorTransform().Equals(NPC->GetConversationCameraAnchor()->GetComponentTransform(), .01f));
	}
	Screen->DeactivateWidget();
	TestTrue(TEXT("Closing while blending restores previous view target"), Controller->GetViewTarget() == Body);
	Body->SetActorLocation(OriginalBodyLocation + FVector(0.f, 70.f, 0.f));
	Screen->ActivateWidget();
	Screen->BindNPCService(*NPC);
	ACameraActor* SecondCamera = Cast<ACameraActor>(Controller->GetViewTarget());
	if (TestNotNull(TEXT("Reopening from another side starts camera"), SecondCamera))
	{
		TestTrue(TEXT("Different approach keeps the same NPC view"), SecondCamera->GetActorTransform().Equals(NPC->GetConversationCameraAnchor()->GetComponentTransform(), .01f));
	}
	Screen->DeactivateWidget();
	Body->SetActorLocation(OriginalBodyLocation);
	// Each placed menu NPC has its own authored shot; the supplier fallback must
	// never redirect the blacksmith to Maru's set.
	ACameraActor* SupplierShot = World->SpawnActor<ACameraActor>(FVector(-900, 0, 200), FRotator::ZeroRotator);
	SupplierShot->Tags.Add(TEXT("PD.Station.SupplierCamera"));
	ACameraActor* BlacksmithShot = World->SpawnActor<ACameraActor>(FVector(400, -200, 160), FRotator(-5, 140, 0));
	BlacksmithShot->Tags.Add(TEXT("PD.Station.Camera.NPC_Blacksmith"));
	BlacksmithShot->GetCameraComponent()->SetFieldOfView(64.f);
	BlacksmithShot->GetCameraComponent()->bOverrideAspectRatioAxisConstraint = true;
	BlacksmithShot->GetCameraComponent()->AspectRatioAxisConstraint = AspectRatio_MaintainXFOV;
	NPC->Tags.Add(TEXT("PD.Station.MenuService"));
	ACameraActor* DirectoryShot = World->SpawnActor<ACameraActor>();
	DirectoryShot->Tags.Add(TEXT("PD.Station.TradersCamera"));
	ACameraActor* HomeShot = World->SpawnActor<ACameraActor>();
	Controller->SetViewTarget(HomeShot);
	Screen->ActivateWidget();
	Screen->BindNPCService(*NPC);
	if (const ACameraActor* Shot = Cast<ACameraActor>(Controller->GetViewTarget()))
	{
		TestTrue(TEXT("Blacksmith resolves its own authored camera"), Shot->GetActorTransform().Equals(BlacksmithShot->GetActorTransform(), .01f));
		TestEqual(TEXT("NPC camera retains authored field of view"), Shot->GetCameraComponent()->FieldOfView, 64.f);
		TestTrue(TEXT("NPC camera retains authored aspect override"), Shot->GetCameraComponent()->bOverrideAspectRatioAxisConstraint != 0);
	}
	else AddError(TEXT("Menu NPC did not open its conversation camera"));
	Screen->DeactivateWidget();
	TestTrue(TEXT("Home shortcut returns to its entry camera even when directory camera exists"), Controller->GetViewTarget() == HomeShot);
	Controller->SetViewTarget(DirectoryShot);
	Screen->ActivateWidget();
	Screen->BindNPCService(*NPC);
	Screen->DeactivateWidget();
	TestTrue(TEXT("Directory entry returns to the directory camera"), Controller->GetViewTarget() == DirectoryShot);
	// CommonUI's replacement entry is configured before its transition activates it.
	Screen->BindNPCService(*NPC);
	TestTrue(TEXT("Configuring an inactive pooled screen keeps its entry camera"), Controller->GetViewTarget() == DirectoryShot);
	Screen->ActivateWidget();
	TestTrue(TEXT("Activation starts the pending NPC camera"), Controller->GetViewTarget() && Controller->GetViewTarget()->GetActorTransform().Equals(BlacksmithShot->GetActorTransform(), .01f));
	Screen->DeactivateWidget();
	TestTrue(TEXT("Deferred NPC camera returns to the directory"), Controller->GetViewTarget() == DirectoryShot);
	Controller->SetViewTarget(Body);
	HomeShot->Destroy(); DirectoryShot->Destroy();
	NPC->Tags.Remove(TEXT("PD.Station.MenuService"));
	SupplierShot->Destroy();
	BlacksmithShot->Destroy();
	Screen->SetServiceTabs({EPDServiceTab::Quest, EPDServiceTab::Upgrade});
	Screen->BindNPCService(*NPC);
	Screen->ShowQuestTab();
	UPDServiceComponent* Service = Controller->FindComponentByClass<UPDServiceComponent>();
	Service->RuntimeState.CompletedQuests.AddUnique(TEXT("Quest_FirstReturn"));
	Screen->ShowQuestTab();
	const UDataTable* Quests = Service->GetServiceQuests();
	const UDataTable* Research = Service->GetServiceResearch();
	if (!TestNotNull(TEXT("Real quest definitions"), Quests) || !TestNotNull(TEXT("Real research definitions"), Research)) return false;
	TestEqual(TEXT("All 24 Bastatia and Carcass quests imported"), Quests->GetRowNames().Num(), 24);
	const TArray<FName> ResearchIds = Research->GetRowNames();
	const FPDServiceQuestData* Shotgun = Quests->FindRow<FPDServiceQuestData>(TEXT("Quest_Rifle"), TEXT("UI test"));
	if (!TestNotNull(TEXT("Shotgun quest definition"), Shotgun)) return false;
	TestTrue(TEXT("Shotgun requires the first ammo quest"), Shotgun->Prerequisites.Num() == 1 &&
		Shotgun->Prerequisites[0].AllOf.Num() == 1 && Shotgun->Prerequisites[0].AllOf[0].QuestId == FName(TEXT("Quest_FirstAmmo")));
	const FPDServiceQuestData* Backpack = Quests->FindRow<FPDServiceQuestData>(TEXT("Quest_BackpackT2"), TEXT("UI test"));
	TestTrue(TEXT("Prerequisite imported as one group"), Backpack && Backpack->Prerequisites.Num() == 1);
	const FPDServiceQuestData* Boss = Quests->FindRow<FPDServiceQuestData>(TEXT("Quest_Boss_CityHall"), TEXT("UI test"));
	TestTrue(TEXT("Hunter is a manual offer after the first core report"), Boss && !Boss->bAutoAccept && Boss->Prerequisites.Num() == 1
		&& Boss->Prerequisites[0].AllOf.Num() == 1 && Boss->Prerequisites[0].AllOf[0].State == EPDServiceQuestState::Completed
		&& Boss->Prerequisites[0].AllOf[0].QuestId == FName(TEXT("Quest_FirstCore")));
	TArray<UWidget*> Widgets;
	GatherNPCWidgets(Screen, Widgets);
	const FTextProperty* ButtonText = FindFProperty<FTextProperty>(UPDButtonBase::StaticClass(), TEXT("ButtonText"));
	UPDButtonBase* Accept = nullptr;
	for (UWidget* Widget : Widgets)
	{
		UPDButtonBase* Button = Cast<UPDButtonBase>(Widget);
		if (Button && ButtonText->GetPropertyValue_InContainer(Button).EqualTo(UPDServiceViewModel::Text(TEXT("Quest.Accept")))) { Accept = Button; break; }
	}
	if (TestNotNull(TEXT("First available quest has an accept button"), Accept))
	{
		TestTrue(TEXT("Accept enabled despite future material definitions"), Accept->GetIsEnabled());
		Accept->OnClicked().Broadcast();
		TestTrue(TEXT("Actual UI button sends a real authoritative acceptance"), Service->GetRuntimeState().AcceptedQuests.Contains(FName(TEXT("Quest_FirstAmmo"))));
	}
	const auto Capture = [&](const TCHAR* File, FVector2D Resolution = FVector2D(1600, 900))
	{
		if (!FApp::CanEverRender()) return;
		FWidgetRenderer Renderer(false);
		UTextureRenderTarget2D* Target = Renderer.DrawWidget(Slate, Resolution);
		if (!Target) return;
		Renderer.DrawWidget(Target, Slate, Resolution, 0.f);
		FBufferArchive Bytes;
		if (TestTrue(TEXT("Progress screen renders"), FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes)))
		{
			const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/NPCProgress");
			IFileManager::Get().MakeDirectory(*Directory, true);
			TestTrue(TEXT("Progress screenshot saved"), FFileHelper::SaveArrayToFile(Bytes, *(Directory / File)));
		}
	};
	Capture(TEXT("Quests.png"));
	{
		// 의뢰 화면은 왼쪽 목록 | 오른쪽 상세 두 칸이다.
		const UWidget* ListHost = FindNPCWidget(Screen, TEXT("QuestListHost"));
		const UWidget* Detail = FindNPCWidget(Screen, TEXT("QuestDetailPanel"));
		TestTrue(TEXT("Station quest page shows both the list and details"), ListHost && ListHost->IsVisible() && Detail && Detail->IsVisible());
	}
	// 선행 조건 문구: `&` 묶음은 "그리고", 묶음 사이는 "또는", `:Accepted`는 "수락"(통합 #60).
	const auto QuestTitle = [Quests](const TCHAR* Id)
	{
		const FPDServiceQuestData* Row = Quests->FindRow<FPDServiceQuestData>(Id, TEXT("UI test"), false);
		return Row ? UPDServiceViewModel::Text(*Row->TitleKey.ToString()) : FText::GetEmpty();
	};
	const auto SelectQuest = [&](const TCHAR* Id, UUserWidget* QuestScreen = nullptr)
	{
		const FText Title = QuestTitle(Id);
		TArray<UWidget*> All;
		GatherNPCWidgets(QuestScreen ? QuestScreen : Screen, All);
		for (UWidget* Widget : All)
		{
			UPDButtonBase* Button = Cast<UPDButtonBase>(Widget);
			if (Button && ButtonText->GetPropertyValue_InContainer(Button).EqualTo(Title))
			{
				Button->OnClicked().Broadcast();
				return true;
			}
		}
		return false;
	};
	const auto HasText = [&](const FText& Expected)
	{
		TArray<UWidget*> All;
		GatherNPCWidgets(Screen, All);
		return All.ContainsByPredicate([&Expected](const UWidget* Widget)
		{
			const UCommonTextBlock* Block = Cast<UCommonTextBlock>(Widget);
			return Block && Block->GetText().EqualTo(Expected);
		});
	};
	TestFalse(TEXT("Future locked quests are absent from the active NPC list"), SelectQuest(TEXT("Quest_Rifle")));
	const UWidget* ActiveListHost = FindNPCWidget(Screen, TEXT("QuestListHost"));
	const auto Evaluation=Service->EvaluateQuest(TEXT("Quest_FirstAmmo"));
	TestTrue(TEXT("Actual NPC notice uses the common submission reason"),HasText(PDQuestPresentation::SubmissionReason(Evaluation)));
	if(const auto* Submit=Cast<UPDButtonBase>(FindNPCWidget(Screen,TEXT("QuestAction"))))
	{
		TestEqual(TEXT("NPC action availability matches the common evaluation"),Submit->GetIsEnabled(),Evaluation.bCanSubmit);
		TestTrue(TEXT("An accepted quest with unmet goals is labeled In Progress"),
			Evaluation.bAccepted && !Evaluation.bGoalsMet && !Submit->GetIsEnabled()
			&& ButtonText->GetPropertyValue_InContainer(Submit).ToString() == TEXT("진행 중"));
	}
	TestTrue(TEXT("The station retains its quest list when one quest is active"), ActiveListHost && ActiveListHost->IsVisible());
	const auto* QuestMaterialSlots = Cast<UPanelWidget>(FindNPCWidget(Screen, TEXT("QuestMaterialSlots")));
	TestTrue(TEXT("Accepted quest renders actual material slots"), QuestMaterialSlots && QuestMaterialSlots->GetChildrenCount() > 0);
	// Locked recipes remain readable/selectable and explain which quest unlocks them.
	const auto OriginalServiceItems = Service->ServiceItems;
	UDataTable* Items = NewObject<UDataTable>();
	Items->RowStruct = FPDServiceItemData::StaticStruct();
	FPDServiceItemData LockedRecipe;
	LockedRecipe.ItemId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Pistol.Advanced"), false);
	LockedRecipe.CraftNPC = TEXT("NPC_Blacksmith");
	LockedRecipe.CraftYield = 12;
	FPDServiceIngredient Material;
	Material.ItemId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal"), false);
	Material.Count = 1;
	LockedRecipe.Materials = {Material};
	Items->AddRow(TEXT("A_Locked"), LockedRecipe);
	FPDServiceItemData OpenRecipe = LockedRecipe;
	OpenRecipe.ItemId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Pistol.Basic"), false);
	OpenRecipe.bInitiallyUnlocked = true;
	Items->AddRow(TEXT("B_Open"), OpenRecipe);
	Service->ServiceItems = Items;
	UClass* StationCraftClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/PADO/UI/NPC/WBP_NPCCraftView_Station.WBP_NPCCraftView_Station_C"));
	if (!TestNotNull(TEXT("Station craft layout class"), StationCraftClass)) return false;
	TestEqual(TEXT("The production screen supplies the craft layout"), Screen->CraftViewClass.Get(), StationCraftClass);
	Screen->SetServiceTabs({EPDServiceTab::Craft, EPDServiceTab::Quest, EPDServiceTab::Upgrade});
	Screen->ShowServiceTab(EPDServiceTab::Craft);
	Capture(TEXT("Craft.png"));
	UVerticalBox* CraftHost = Cast<UVerticalBox>(PDNPCDesigner::FindWidget(Screen, TEXT("PendingPage")));
	UUserWidget* CraftLayout = CraftHost && CraftHost->GetChildrenCount() ? Cast<UUserWidget>(CraftHost->GetChildAt(0)) : nullptr;
	if (!TestNotNull(TEXT("Craft layout is an authored Widget Blueprint"), CraftLayout)) return false;
	TestTrue(TEXT("Craft mounts the actual station WBP"), CraftLayout->GetClass() == StationCraftClass);
	TestNotNull(TEXT("Craft list has its own panel"), CraftLayout->GetWidgetFromName(TEXT("CraftListPanel")));
	TestNotNull(TEXT("Craft detail has its own panel"), CraftLayout->GetWidgetFromName(TEXT("CraftDetailPanel")));
	TestNull(TEXT("The detail panel has no maximum-batch banner"), CraftLayout->GetWidgetFromName(TEXT("CraftAvailableBand")));
	UEditableTextBox* CraftQuantityInput = Cast<UEditableTextBox>(CraftLayout->GetWidgetFromName(TEXT("CraftQuantity")));
	TestNotNull(TEXT("Craft repetitions can be entered"), CraftQuantityInput);
	if (CraftQuantityInput)
	{
		auto* RecipeRows = Cast<UPanelWidget>(CraftLayout->GetWidgetFromName(TEXT("CraftItemSlots")));
		UWidget* FirstRecipe = RecipeRows && RecipeRows->GetChildrenCount() ? RecipeRows->GetChildAt(0) : nullptr;
		UWidget* FirstTooltip = FirstRecipe ? FirstRecipe->GetToolTip() : nullptr;
		CraftQuantityInput->OnTextCommitted.Broadcast(FText::FromString(TEXT("999")), ETextCommit::OnEnter);
		TestTrue(TEXT("Refreshing quantity preserves the designer layout instance"), CraftHost->GetChildAt(0) == CraftLayout);
		TestTrue(TEXT("Changing quantity reuses the recipe entry"), FirstRecipe && RecipeRows->GetChildAt(0) == FirstRecipe);
		TestTrue(TEXT("Changing quantity reuses its tooltip"), FirstRecipe && FirstRecipe->GetToolTip() == FirstTooltip);
		TestEqual(TEXT("Unavailable quantity clamps to one"), CraftQuantityInput->GetText().ToString(), FString(TEXT("1")));
	}
	TArray<UWidget*> CraftWidgets;
	GatherNPCWidgets(CraftLayout, CraftWidgets);
	bool bSelectedRecipeHasNPCStyle = false;
	for (UWidget* Widget : CraftWidgets)
		if (auto* Button = Cast<UPDButtonBase>(Widget); Button && Button->GetSelected())
			bSelectedRecipeHasNPCStyle |= Button->GetStyle() && Button->GetStyle()->IsA<UPDNPCButtonStyle>();
	TestTrue(TEXT("Selected recipe uses the NPC button style after construction"), bSelectedRecipeHasNPCStyle);
	const FString UnlockName = UPDServiceViewModel::Text(TEXT("Quest.Quest_FirstAmmo.Title")).ToString();
	if (auto* Reason = Cast<UCommonTextBlock>(CraftLayout->GetWidgetFromName(TEXT("CraftActionReason"))))
	{
		TestTrue(TEXT("Disabled crafting explains missing materials beside the action"), Reason->GetText().EqualTo(UPDServiceViewModel::Text(TEXT("Reject.NotEnoughItems"))));
		TestTrue(TEXT("Disabled action does not disable its explanation"), Reason->GetIsEnabled() && Reason->IsVisible());
	}
	auto* Entries = Cast<UPanelWidget>(CraftLayout->GetWidgetFromName(TEXT("CraftItemSlots")));
	const auto ShortageBadge = [](const UWidget* Row) -> const UWidget*
	{
		const auto* Card = Cast<UUserWidget>(Row);
		return Card ? Card->GetWidgetFromName(TEXT("CraftMaterialShortageBadge")) : nullptr;
	};
	const auto RecipeShowsShortage = [&ShortageBadge](const UWidget* Row)
	{
		const auto* Badge = ShortageBadge(Row);
		return Badge && Badge->IsVisible();
	};
	const auto AvailableIcon = [](const UWidget* Row) -> const UImage*
	{
		const auto* Card = Cast<UUserWidget>(Row);
		return Card ? Cast<UImage>(Card->GetWidgetFromName(TEXT("CraftMaterialAvailableIcon"))) : nullptr;
	};
	if (Entries && TestEqual(TEXT("Both recipe states are inspectable"), Entries->GetChildrenCount(), 2))
	{
		const auto* OpenRow = Cast<UPDButtonBase>(Entries->GetChildAt(0));
		const auto* Badge = ShortageBadge(OpenRow);
		TestTrue(TEXT("An unlocked recipe shows its shortage on the recipe grid and stays selectable"),
			OpenRow && OpenRow->GetIsEnabled() && RecipeShowsShortage(OpenRow));
		const auto* Available = AvailableIcon(OpenRow);
		TestTrue(TEXT("The shortage and availability share a position and only shortage is visible"),
			Badge && Available && Available->GetParent() == Badge->GetParent() && !Available->IsVisible());
		if (TestNotNull(TEXT("The recipe has a material-shortage badge"), Badge))
		{
			TestTrue(TEXT("The shortage icon explains its meaning on hover"),
				Badge->GetToolTipText().EqualTo(UPDServiceViewModel::Text(TEXT("Reject.NotEnoughItems"))));
			const auto* Icon = Cast<UImage>(OpenRow->GetWidgetFromName(TEXT("ShortageMaterialIcon")));
			const auto* Slash = Cast<UImage>(OpenRow->GetWidgetFromName(TEXT("ShortageSlash")));
			TestTrue(TEXT("Missing materials uses the material pictogram with a diagonal stroke"),
				Icon && Icon->GetBrush().GetResourceObject() && Slash && !FMath::IsNearlyZero(Slash->GetRenderTransformAngle()));
		}
		auto* LockedRow = Cast<UUserWidget>(Entries->GetChildAt(1));
		auto* LockedButton = LockedRow ? Cast<UPDButtonBase>(LockedRow) : nullptr;
		if (TestNotNull(TEXT("Locked recipe has a real selection button"), LockedButton))
		{
			TestTrue(TEXT("Locked recipe can be selected"), LockedButton->GetIsEnabled());
			TestTrue(TEXT("Locked recipe displays a lock glyph"), LockedRow->GetWidgetFromName(TEXT("ServiceLock"))->IsVisible());
			const auto* Lock = LockedRow->GetWidgetFromName(TEXT("ServiceLock"));
			TestTrue(TEXT("Recipe renders the shared station lock badge"), Lock && Lock->GetClass()->GetName() == TEXT("WBP_StationItemLockBadge_C"));
			TestFalse(TEXT("Recipe lock has priority over material shortage"), RecipeShowsShortage(LockedRow));
			const auto* LockedAvailable = AvailableIcon(LockedRow);
			TestTrue(TEXT("Locked recipes hide the available icon"), LockedAvailable && !LockedAvailable->IsVisible());
			TestFalse(TEXT("Recipe grid avoids repeating the full unlock explanation"), LockedRow->GetWidgetFromName(TEXT("ItemStatus"))->IsVisible());
			const auto* Style = LockedButton->GetStyle();
			TestTrue(TEXT("Recipe selection has an authored item visual"), Style && (LockedRow->GetWidgetFromName(TEXT("RecipeIcon")) || LockedRow->GetWidgetFromName(TEXT("ItemVisual"))));
			LockedButton->OnClicked().Broadcast();
			const auto* Unlock = Cast<UTextBlock>(CraftLayout->GetWidgetFromName(TEXT("CraftUnlock")));
			TestTrue(TEXT("Selected locked recipe names its unlocking quest in the inspector"), Unlock && Unlock->GetText().ToString().Contains(UnlockName));
			const auto* Reason = Cast<UCommonTextBlock>(CraftLayout->GetWidgetFromName(TEXT("CraftActionReason")));
			TestTrue(TEXT("Inspecting locked recipe explains the disabled action"), Reason && Reason->GetText().EqualTo(UPDServiceViewModel::Text(TEXT("Reject.Locked"))));
			Capture(TEXT("Craft-Locked.png"));
		}
	}
	// Returning from inventory may rebind the service and clear the page's state.
	// Restore the inspected recipe and batch against current inventory, not the old maximum.
	const FPDNPCMenuBookmark LockedBookmark = Screen->CaptureMenuBookmark();
	TestEqual(TEXT("Craft bookmark captures the inspected locked recipe"), LockedBookmark.OfferId, LockedRecipe.ItemId.GetTagName());
	UPDInventoryComponent* CraftInventory = Controller->PlayerState->FindComponentByClass<UPDInventoryComponent>();
	if (!TestNotNull(TEXT("Craft inventory"), CraftInventory)) return false;
	TestTrue(TEXT("Seed first valid material stack"), CraftInventory->ServerCreateInStash(Material.ItemId, 5) == EPDItemContainerResult::Success);
	TestTrue(TEXT("Seed second valid material stack"), CraftInventory->ServerCreateInStash(Material.ItemId, 5) == EPDItemContainerResult::Success);
	if (auto* OpenButton = Entries && Entries->GetChildrenCount() ? Cast<UPDButtonBase>(Entries->GetChildAt(0)) : nullptr)
	{
		OpenButton->OnClicked().Broadcast();
		TestFalse(TEXT("Stash materials clear the shortage badge from the recipe list"), RecipeShowsShortage(OpenButton));
		const auto* Available = AvailableIcon(OpenButton);
		const auto* ShortageIcon = Cast<UImage>(OpenButton->GetWidgetFromName(TEXT("ShortageMaterialIcon")));
		TestTrue(TEXT("Sufficient materials show the green material icon on the recipe card"), Available && Available->IsVisible()
			&& Available->GetColorAndOpacity().G > Available->GetColorAndOpacity().R && ShortageIcon
			&& Available->GetBrush().GetResourceObject() == ShortageIcon->GetBrush().GetResourceObject());
		TestFalse(TEXT("The shortage band is hidden when crafting is available"), CraftLayout->GetWidgetFromName(TEXT("CraftActionReasonBand"))->IsVisible());
		Capture(TEXT("Craft-Available.png"));
	}
	if (CraftQuantityInput) CraftQuantityInput->OnTextCommitted.Broadcast(FText::FromString(TEXT("4")), ETextCommit::OnEnter);
	auto* RecipeScroll = Cast<UScrollBox>(CraftLayout->GetWidgetFromName(TEXT("CraftListScroll")));
	if (TestNotNull(TEXT("Craft list scroll"), RecipeScroll)) RecipeScroll->SetScrollOffset(64.f);
	const FPDNPCMenuBookmark CraftBookmark = Screen->CaptureMenuBookmark();
	TestEqual(TEXT("Craft bookmark captures recipe identity instead of a trade offer"), CraftBookmark.OfferId, OpenRecipe.ItemId.GetTagName());
	TestEqual(TEXT("Craft bookmark captures batch quantity"), CraftBookmark.Quantity, 4);
	Screen->BindNPCService(*NPC);
	Screen->RestoreMenuBookmark(CraftBookmark);
	TestEqual(TEXT("Rebinding then returning restores the craft tab"), Screen->GetActiveTab(), EPDServiceTab::Craft);
	TestEqual(TEXT("Rebinding then returning restores the batch"), Screen->CaptureMenuBookmark().Quantity, 4);
	if (RecipeScroll) TestEqual(TEXT("Returning restores the recipe list's requested offset"), RecipeScroll->GetScrollOffset(), CraftBookmark.ScrollOffset);
	TestTrue(TEXT("Inventory can change while the craft page is away"), CraftInventory->ServerConsumeFromInventoryThenStash(Material.ItemId, 8) == EPDItemContainerResult::Success);
	Screen->BindNPCService(*NPC);
	Screen->RestoreMenuBookmark(CraftBookmark);
	TestEqual(TEXT("Returning clamps the old batch to current materials"), Screen->CaptureMenuBookmark().Quantity, 2);
	FPDNPCMenuBookmark RemovedRecipe = CraftBookmark;
	RemovedRecipe.OfferId = TEXT("Item.RemovedRecipe");
	Screen->RestoreMenuBookmark(RemovedRecipe);
	TestEqual(TEXT("A removed recipe falls back to an available recipe"), Screen->CaptureMenuBookmark().OfferId, OpenRecipe.ItemId.GetTagName());
	TestEqual(TEXT("A fallback recipe starts with one batch"), Screen->CaptureMenuBookmark().Quantity, 1);
	Screen->RestoreMenuBookmark(LockedBookmark);
	TestEqual(TEXT("Returning preserves a locked recipe being inspected"), Screen->CaptureMenuBookmark().OfferId, LockedRecipe.ItemId.GetTagName());
	if (auto* Confirm = Cast<UPDButtonBase>(CraftLayout->GetWidgetFromName(TEXT("CraftConfirmButton"))))
		TestFalse(TEXT("Restoring a bookmark never unlocks crafting"), Confirm->GetIsEnabled());
	TestTrue(TEXT("Remove remaining fixture materials"), CraftInventory->ServerConsumeFromInventoryThenStash(Material.ItemId, 2) == EPDItemContainerResult::Success);
	Screen->ShowServiceTab(EPDServiceTab::Craft);
	if (Entries && Entries->GetChildrenCount())
	{
		const auto* Row = Entries->GetChildAt(0);
		const auto* Available = AvailableIcon(Row);
		TestTrue(TEXT("Spending the final material restores shortage on the unselected recipe"),
			RecipeShowsShortage(Row) && Available && !Available->IsVisible());
	}
	UDataTable* EmptyRecipes = NewObject<UDataTable>();
	EmptyRecipes->RowStruct = FPDServiceItemData::StaticStruct();
	Service->ServiceItems = EmptyRecipes;
	Screen->ShowServiceTab(EPDServiceTab::Craft);
	TestTrue(TEXT("Empty recipe list clears the previous recipe identity"), Screen->CaptureMenuBookmark().OfferId.IsNone());
	if (const auto* Count = Cast<UCommonTextBlock>(CraftLayout->GetWidgetFromName(TEXT("CraftRecipeCount"))))
		TestTrue(TEXT("Empty recipe list clears its visible recipe count"), Count->GetText().ToString().Contains(TEXT("0")));
	if (CraftQuantityInput) TestEqual(TEXT("Empty recipe list resets visible batch quantity"), CraftQuantityInput->GetText().ToString(), FString(TEXT("1")));
	if (auto* Confirm = Cast<UPDButtonBase>(CraftLayout->GetWidgetFromName(TEXT("CraftConfirmButton"))))
		TestFalse(TEXT("Empty recipe list has no craft action"), Confirm->GetIsEnabled());
	Service->ServiceItems = OriginalServiceItems;
	FPDNPCMenuBookmark CoreRecipe;
	CoreRecipe.ServiceTab = EPDServiceTab::Craft;
	CoreRecipe.OfferId = TEXT("Item.Id.Core.Lesser");
	Screen->RestoreMenuBookmark(CoreRecipe);
	TestEqual(TEXT("Blacksmith craft includes the production core recipe"), Screen->CaptureMenuBookmark().OfferId, CoreRecipe.OfferId);
	if (auto* Confirm = Cast<UPDButtonBase>(CraftLayout->GetWidgetFromName(TEXT("CraftConfirmButton"))))
		TestFalse(TEXT("Moving core craft preserves the quest unlock"), Confirm->GetIsEnabled());
	const FGameplayTag CoreTag = FGameplayTag::RequestGameplayTag(CoreRecipe.OfferId);
	const FGameplayTag FragmentTag = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Material.CoreFragment"));
	auto* CoreRuntime = FindFProperty<FStructProperty>(UPDServiceComponent::StaticClass(), TEXT("RuntimeState"))->ContainerPtrToValuePtr<FPDServiceRuntimeState>(Service);
	CoreRuntime->UnlockedItems.AddTag(CoreTag);
	TestTrue(TEXT("Core recipe fixture supplies bag fragments"), CraftInventory->ServerCreateItem(FragmentTag, 2) == EPDItemContainerResult::Success);
	Screen->RestoreMenuBookmark(CoreRecipe);
	const auto FindSelectedRecipe = [Entries]() -> const UPDButtonBase*
	{
		if (Entries) for (const UWidget* Row : Entries->GetAllChildren())
			if (const auto* Card = Cast<UPDButtonBase>(Row); Card && Card->GetSelected()) return Card;
		return nullptr;
	};
	TestTrue(TEXT("An unlocked core recipe with half of its fragments shows the shortage badge"), RecipeShowsShortage(FindSelectedRecipe()));
	TestTrue(TEXT("Core recipe fixture supplies stash fragments"), CraftInventory->ServerCreateInStash(FragmentTag, 2) == EPDItemContainerResult::Success);
	const int32 CoresBefore = CraftInventory->CountIncludingStash(CoreTag);
	Screen->RestoreMenuBookmark(CoreRecipe);
	const auto* CoreCard = FindSelectedRecipe();
	TestTrue(TEXT("Bag and stash fragments together clear the core recipe's shortage badge"), CoreCard && !RecipeShowsShortage(CoreCard));
	if (auto* Confirm = Cast<UPDButtonBase>(CraftLayout->GetWidgetFromName(TEXT("CraftConfirmButton"))))
	{
		TestTrue(TEXT("Unlocked core is craftable at the blacksmith"), Confirm->GetIsEnabled());
		Confirm->OnClicked().Broadcast();
	}
	TestEqual(TEXT("Blacksmith craft consumes all four production fragments"), CraftInventory->CountIncludingStash(FragmentTag), 0);
	TestEqual(TEXT("Blacksmith craft grants one production core"), CraftInventory->CountIncludingStash(CoreTag), CoresBefore + 1);
	CoreRuntime->UnlockedItems.RemoveTag(CoreTag);
	NPC->SetData(NPCs, TEXT("NPC_CoreSpecialist"));
	UClass* StationResearchClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/PADO/UI/NPC/WBP_NPCResearchOrbitView_Station.WBP_NPCResearchOrbitView_Station_C"));
	UClass* StationTrackClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/PADO/UI/NPC/WBP_NPCResearchOrbitNode_Station.WBP_NPCResearchOrbitNode_Station_C"));
	UClass* StationStageRowClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/PADO/UI/NPC/WBP_NPCResearchStep_Station.WBP_NPCResearchStep_Station_C"));
	if (!TestNotNull(TEXT("Station research WBP"), StationResearchClass) || !TestNotNull(TEXT("Station research track WBP"), StationTrackClass)
		|| !TestNotNull(TEXT("Station research stage row WBP"), StationStageRowClass)) return false;
	TestEqual(TEXT("The production screen supplies the research layout"), Screen->ResearchViewClass.Get(), StationResearchClass);
	TestEqual(TEXT("The production screen supplies the research track"), Screen->ResearchTrackClass.Get(), StationTrackClass);
	TestEqual(TEXT("The production screen supplies the research stage row"), Screen->ResearchStageRowClass.Get(), StationStageRowClass);
	Screen->BindNPCService(*NPC);
	const TArray<EPDServiceTab> DoctorTabs = PDServiceNPCUI::GetTabs(*NPC);
	TestTrue(TEXT("Doctor offers research and quests without duplicate core crafting"), DoctorTabs.Num() == 2 && DoctorTabs.Contains(EPDServiceTab::Upgrade) && DoctorTabs.Contains(EPDServiceTab::Quest));
	Screen->SetServiceTabs(DoctorTabs);
	Screen->ShowServiceTab(EPDServiceTab::Upgrade);
	TestTrue(TEXT("Research mounts the actual station WBP"), CraftHost->GetChildAt(0)->GetClass() == StationResearchClass);
	if (CraftQuantityInput)
	{
		UWidget* ResearchLayout = CraftHost->GetChildAt(0);
		CraftQuantityInput->OnTextCommitted.Broadcast(FText::FromString(TEXT("1")), ETextCommit::OnUserMovedFocus);
		TestTrue(TEXT("A delayed craft commit leaves the research page mounted"),
			ResearchLayout && ResearchLayout != CraftLayout && CraftHost->GetChildAt(0) == ResearchLayout);
	}
	Capture(TEXT("Research.png"));
	TestEqual(TEXT("Viewing research never upgrades it"), Service->GetRuntimeState().ResearchLevels.Num(), 0);
	const auto Nodes = [&]
	{
		TArray<UWidget*> All; GatherNPCWidgets(Screen, All);
		TArray<UPDResearchStageButton*> Result;
		for (UWidget* Widget : All) if (auto* Node = Cast<UPDResearchStageButton>(Widget); Node && Node->GetName().StartsWith(TEXT("ResearchNode_"))) Result.Add(Node);
		return Result;
	};
	const auto Orbits = [&]
	{
		TArray<UWidget*> All; GatherNPCWidgets(Screen, All);
		TArray<UPDResearchStageButton*> Result;
		for (UWidget* Widget : All) if (auto* Node = Cast<UPDResearchStageButton>(Widget); Node && Node->GetName().StartsWith(TEXT("ResearchOrbit_"))) Result.Add(Node);
		return Result;
	};
	const auto PurchaseButton = [&]() -> UPDButtonBase*
	{
		TArray<UWidget*> All; GatherNPCWidgets(Screen, All);
		for (UWidget* Widget : All) if (Widget->GetName().StartsWith(TEXT("ResearchPurchase"))) return Cast<UPDButtonBase>(Widget);
		return nullptr;
	};
	// Route a real down/up pair through Slate and the internal CommonUI button.
	// Broadcasting OnClicked directly cannot detect an unbound/missing input root.
	const auto ClickResearchNode = [&](UPDResearchStageButton* Node)
	{
		auto* InputRoot = Cast<UCommonButtonInternalBase>(Node->GetRootWidget());
		if (!TestNotNull(TEXT("Stage has a real CommonUI input root"), InputRoot)) return;
		TestTrue(TEXT("Internal pointer click is bound"), InputRoot->OnClicked.IsBound());
		TSharedRef<SVirtualWindow> Window = SNew(SVirtualWindow).Size(FVector2D(1600, 900));
		Window->SetContent(Slate);
		FSlateApplication::Get().RegisterVirtualWindow(Window);
		ON_SCOPE_EXIT { FSlateApplication::Get().UnregisterVirtualWindow(Window); Window->SetContent(SNullWidget::NullWidget); };
		Window->SlatePrepass(1.f);
		FArrangedChildren Arranged(EVisibility::Visible);
		Arranged.AddWidget(FArrangedWidget(Window, FGeometry::MakeRoot(FVector2D(1600, 900), FSlateLayoutTransform())));
		FWidgetPath Path(Window, Arranged);
		// The internal widget returns an outer SBox; route to its content so the
		// path also includes the SCommonButton that actually handles the mouse.
		if (!TestTrue(TEXT("Pointer path reaches stage content"), Path.ExtendPathTo(FWidgetMatcher(InputRoot->GetContent()->TakeWidget()), EVisibility::Visible))) return;
		// UE 5.8 pointer routing requires a position entry for every arranged widget.
		TArray<FWidgetAndPointer> PointerPath;
		for (int32 I = 0; I < Path.Widgets.Num(); ++I) PointerPath.Emplace(Path.Widgets[I]);
		Path = FWidgetPath(PointerPath);
		const FVector2D Point = Path.Widgets.Last().Geometry.GetAbsolutePositionAtCoordinates(FVector2D(.5f));
		FPointerEvent Down(0, Point, Point, TSet<FKey>{EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
		FPointerEvent Up(0, Point, Point, TSet<FKey>{}, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
		for (int32 I = 0; I < Path.Widgets.Num(); ++I) Path.Widgets[I].Widget->OnMouseEnter(Path.Widgets[I].Geometry, Down);
		const auto* States = Cast<UWidgetSwitcher>(Node->GetWidgetFromName(TEXT("StageStates")));
		TestTrue(TEXT("Stage WBP has a distinct hover presentation"), States && States->GetNumWidgets() == 5);
		TestTrue(TEXT("Hover uses hover or already-selected state"), States && (States->GetActiveWidgetIndex() == 4 || States->GetActiveWidgetIndex() == 3));
		TestTrue(TEXT("Stage handles mouse down"), FSlateApplication::Get().RoutePointerDownEvent(Path, Down).IsEventHandled());
		TestTrue(TEXT("Stage handles mouse up"), FSlateApplication::Get().RoutePointerUpEvent(Path, Up).IsEventHandled());
	};
	const auto CheckTrackProgress = [this, Research](const UPDResearchStageButton& Track, int32 Completed)
	{
		const auto* Progress = Cast<UCommonTextBlock>(Track.GetWidgetFromName(TEXT("TrackProgress")));
		FString Id = Track.GetFName().GetPlainNameString();
		Id.RemoveFromStart(TEXT("ResearchOrbit_"));
		const auto* Row = Research->FindRow<FPDServiceResearchData>(FName(*Id), TEXT("Research progress"));
		if (TestNotNull(TEXT("Research card has a definition"), Row) && TestNotNull(TEXT("Research card has a progress label"), Progress))
		{
			const FText Expected = FText::Format(UPDServiceViewModel::Text(TEXT("Research.UI.Count")), FText::AsNumber(Completed), FText::AsNumber(Row->Values.Num()));
			TestTrue(TEXT("Research card shows confirmed progress"), Progress->IsVisible() && Progress->GetText().EqualTo(Expected));
		}
	};
	TestEqual(TEXT("Every research definition has a card"), Orbits().Num(), ResearchIds.Num());
	TestEqual(TEXT("Selected research has five stage selectors"), Nodes().Num(), 5);
	for (const auto* Track : Orbits()) CheckTrackProgress(*Track, 0);
	const auto ExistingOrbits = Orbits();
	for (auto* Orbit : ExistingOrbits) if (Orbit->GetName().StartsWith(TEXT("ResearchOrbit_Research_CarryWeight"))) { ClickResearchNode(Orbit); break; }
	TestTrue(TEXT("Choosing research reuses the existing cards"), Orbits() == ExistingOrbits);
	TestEqual(TEXT("Choosing a card selects its research without spending"), Screen->CaptureMenuBookmark().OfferId, FName(TEXT("Research_CarryWeight")));
	TestEqual(TEXT("Choosing a card never buys a level"), Service->GetRuntimeState().ResearchLevels.Num(), 0);
	for (auto* Orbit : Orbits()) if (Orbit->GetName().StartsWith(TEXT("ResearchOrbit_Research_MaxHealth"))) { ClickResearchNode(Orbit); break; }
	TestFalse(TEXT("Research does not show stale effect-disconnected warning"), HasText(UPDServiceViewModel::Text(TEXT("Research.EffectsPending"))));
	TestFalse(TEXT("Research does not show stale persistence-disconnected warning"), HasText(UPDServiceViewModel::Text(TEXT("Status.RuntimeOnly"))));
	if (auto* Buy = PurchaseButton()) TestFalse(TEXT("Locked research cannot be purchased"), Buy->GetIsEnabled());
	// Isolate UI purchase states with an existing catalog item; production definitions stay unchanged.
	UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Body);
	UDataTable* UIResearch = NewObject<UDataTable>(); UIResearch->RowStruct = FPDServiceResearchData::StaticStruct();
	const FGameplayTag CostTag = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal"));
	for (FName Id : Research->GetRowNames())
	{
		FPDServiceResearchData Row = *Research->FindRow<FPDServiceResearchData>(Id, TEXT("Research UI test"));
		Row.CostItemId = CostTag.GetTagName();
		UIResearch->AddRow(Id, Row);
	}
	FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(), TEXT("ServiceResearch"))->SetPropertyValue_InContainer(Service, FSoftObjectPtr(UIResearch));
	{
		const FName ExtraId(TEXT("Research_ZZ_AdditionalTrack"));
		const auto ExtraRow = *UIResearch->FindRow<FPDServiceResearchData>(TEXT("Research_MaxHealth"), TEXT("Additional research card"));
		UIResearch->AddRow(ExtraId, ExtraRow);
		Screen->ShowServiceTab(EPDServiceTab::Upgrade);
		auto* Cards = Cast<UPanelWidget>(FindNPCWidget(Screen, TEXT("ResearchCards")));
		auto* Scroll = Cast<UScrollBox>(FindNPCWidget(Screen, TEXT("ResearchTrackScroll")));
		if (!TestNotNull(TEXT("Research list scrolls inside the board"), Scroll)
			|| !TestNotNull(TEXT("Data-driven research cards share one panel"), Cards)) return false;
		TestEqual(TEXT("Adding a research row creates an additional card"), Cards->GetChildrenCount(), ResearchIds.Num() + 1);
		auto* Card = Cast<UPDResearchStageButton>(Cards->GetChildAt(Cards->GetChildrenCount() - 1));
		if (!TestNotNull(TEXT("Additional research uses the normal selector"), Card)) return false;
		const auto* Name = Cast<UCommonTextBlock>(Card->GetWidgetFromName(TEXT("TrackName")));
		TestTrue(TEXT("A new research row supplies its own display title"), Name && Name->GetText().EqualTo(UPDServiceViewModel::Text(*ExtraRow.TitleKey.ToString())));
		if (FApp::CanEverRender())
		{
			FWidgetRenderer Renderer(false);
			const FVector2D Size(1600, 900);
			Renderer.DrawWidget(Slate, Size);
			const float End = Scroll->GetScrollOffsetOfEnd();
			TestTrue(TEXT("Additional research extends the scroll area"), End > 0.f);
			Scroll->SetScrollOffset(End);
			Renderer.DrawWidget(Slate, Size);
			const FGeometry& CardGeometry = Card->GetCachedGeometry();
			TestTrue(TEXT("Scrolling exposes the additional card for pointer input"),
				Scroll->GetCachedGeometry().IsUnderLocation(CardGeometry.GetAbsolutePositionAtCoordinates(FVector2D(.5f))));
		}
		ClickResearchNode(Card);
		TestEqual(TEXT("Additional card opens the matching inspector"), Screen->CaptureMenuBookmark().OfferId, ExtraId);
		TestEqual(TEXT("Inspecting additional research does not buy a level"), Service->GetRuntimeState().ResearchLevels.Num(), 0);
		UIResearch->RemoveRow(ExtraId);
		Scroll->ScrollToStart();
		Screen->ShowServiceTab(EPDServiceTab::Upgrade);
		TestEqual(TEXT("Removing the row also removes its card"), Cards->GetChildrenCount(), ResearchIds.Num());
	}
	FPDServiceRuntimeState* Runtime = FindFProperty<FStructProperty>(UPDServiceComponent::StaticClass(), TEXT("RuntimeState"))->ContainerPtrToValuePtr<FPDServiceRuntimeState>(Service);
	Runtime->UnlockedServices.AddUnique(TEXT("Research"));
	Screen->ShowServiceTab(EPDServiceTab::Upgrade);
	if (auto* Buy = PurchaseButton()) TestFalse(TEXT("Missing materials disable purchase"), Buy->GetIsEnabled());
	TestTrue(TEXT("Research fixture materials"), Inventory->ServerCreateInStash(CostTag, 4) == EPDItemContainerResult::Success);
	Screen->RefreshServiceTrade();
	Screen->ShowServiceTab(EPDServiceTab::Upgrade);
	// Selecting a completed or future node only changes the inspector.
	bool bFoundFutureStage = false;
	for (auto* Node : Nodes()) if (Node->GetName().StartsWith(TEXT("ResearchNode_Research_MaxHealth_Stage3_Node"))) { bFoundFutureStage = true; ClickResearchNode(Node); break; }
	TestTrue(TEXT("Future stage selector exists"), bFoundFutureStage);
	TestEqual(TEXT("Stage selection never purchases"), Runtime->GetResearchLevel(TEXT("Research_MaxHealth")), 0);
	if (auto* Buy = PurchaseButton()) TestFalse(TEXT("Later stage requires the preceding stage"), Buy->GetIsEnabled());
	const FPDNPCMenuBookmark FutureResearch = Screen->CaptureMenuBookmark();
	TestEqual(TEXT("Research bookmark captures the inspected track"), FutureResearch.OfferId, FName(TEXT("Research_MaxHealth")));
	TestEqual(TEXT("Research bookmark captures the inspected future stage"), FutureResearch.Quantity, 3);
	Screen->BindNPCService(*NPC);
	Screen->RestoreMenuBookmark(FutureResearch);
	TestEqual(TEXT("Inventory return restores research inspector"), Screen->CaptureMenuBookmark().Quantity, 3);
	if (auto* Buy = PurchaseButton()) TestFalse(TEXT("Restoring a future stage never permits purchase"), Buy->GetIsEnabled());
	bool bFoundNextStage = false;
	for (auto* Node : Nodes()) if (Node->GetName().StartsWith(TEXT("ResearchNode_Research_MaxHealth_Stage1_Node"))) { bFoundNextStage = true; ClickResearchNode(Node); break; }
	TestTrue(TEXT("Next stage selector exists"), bFoundNextStage);
	if (auto* Buy = PurchaseButton())
	{
		TestTrue(TEXT("Next stage affordable"), Buy->GetIsEnabled());
		Buy->OnClicked().Broadcast();
	}
	TestEqual(TEXT("Opening confirmation never purchases"), Runtime->GetResearchLevel(TEXT("Research_MaxHealth")), 0);
	const int32 Before = Inventory->CountInStash(CostTag);
	// Cancel the two-step confirmation.
	{
		TArray<UWidget*> All; GatherNPCWidgets(Screen, All);
		for (UWidget* Widget : All)
			if (auto* Button = Cast<UPDButtonBase>(Widget); Button && ButtonText->GetPropertyValue_InContainer(Button).EqualTo(UPDServiceViewModel::Text(TEXT("Research.Cancel"))))
			{ Button->OnClicked().Broadcast(); break; }
	}
	TestEqual(TEXT("Cancel preserves materials"), Inventory->CountInStash(CostTag), Before);
	if (auto* Buy = PurchaseButton()) Buy->OnClicked().Broadcast();
	const FPDNPCMenuBookmark ConfirmedInspector = Screen->CaptureMenuBookmark();
	Screen->BindNPCService(*NPC);
	Screen->RestoreMenuBookmark(ConfirmedInspector);
	TestEqual(TEXT("Inventory return never purchases research"), Runtime->GetResearchLevel(TEXT("Research_MaxHealth")), 0);
	TestEqual(TEXT("Inventory return preserves research materials"), Inventory->CountInStash(CostTag), Before);
	if (auto* Buy = PurchaseButton())
		TestTrue(TEXT("Inventory return clears the pending confirmation"), ButtonText->GetPropertyValue_InContainer(Buy).EqualTo(UPDServiceViewModel::Text(TEXT("Research.UI.Purchase"))));
	if (auto* Buy = PurchaseButton()) Buy->OnClicked().Broadcast();
	if (auto* Buy = PurchaseButton()) { Buy->OnClicked().Broadcast(); Buy->OnClicked().Broadcast(); }
	TestEqual(TEXT("Confirmed UI purchase uses existing service"), Runtime->GetResearchLevel(TEXT("Research_MaxHealth")), 1);
	for (const auto* Track : Orbits())
		CheckTrackProgress(*Track, Track->GetName().StartsWith(TEXT("ResearchOrbit_Research_MaxHealth")) ? 1 : 0);
	TestEqual(TEXT("Exactly one stage cost consumed"), Inventory->CountInStash(CostTag), Before - UIResearch->FindRow<FPDServiceResearchData>(TEXT("Research_MaxHealth"), TEXT("Test"))->Costs[0]);
	Screen->ShowDialog(); Screen->ShowServiceTab(EPDServiceTab::Upgrade);
	TestTrue(TEXT("Reopened UI shows confirmed level"), HasText(FText::Format(UPDServiceViewModel::Text(TEXT("Research.UI.Count")), FText::AsNumber(1), FText::AsNumber(5))));
	Capture(TEXT("Research-Unlocked.png"));
	Capture(TEXT("Research-1280x720.png"), FVector2D(1280, 720));
	Capture(TEXT("Research-1024x768.png"), FVector2D(1024, 768));
	// The boss quest belongs to the core specialist.
	Screen->ShowQuestTab();
	TestFalse(TEXT("Unavailable boss quest stays out of the current NPC conversation"), SelectQuest(TEXT("Quest_Boss_CityHall")));
	Capture(TEXT("QuestBossPrerequisite.png"));
	// The station catalog uses the same actionable quest list as the NPC page.
	if (TestNotNull(TEXT("Production screen exposes its station catalog marker"),
		PDNPCDesigner::FindWidget(Screen, TEXT("StationCatalogLayout"))))
	{
		NPC->SetData(NPCs, TEXT("NPC_Supplier"));
		Screen->BindNPCService(*NPC);
		Screen->ShowQuestTab();
		TestFalse(TEXT("Station hides future supplier quests"), SelectQuest(TEXT("Quest_BackpackT3")));
		NPC->SetData(NPCs, TEXT("NPC_Blacksmith"));
		Screen->BindNPCService(*NPC);
		Screen->ShowQuestTab();
		TestTrue(TEXT("Station retains an accepted quest"), SelectQuest(TEXT("Quest_FirstAmmo")));
		TestFalse(TEXT("Station hides the locked successor of an active quest"), SelectQuest(TEXT("Quest_Rifle")));
		Runtime->CompletedQuests.AddUnique(TEXT("Quest_FirstAmmo"));
		Screen->BindNPCService(*NPC);
		Screen->ShowQuestTab();
		TestFalse(TEXT("Completed quests leave the current list"), SelectQuest(TEXT("Quest_FirstAmmo")));
		TestTrue(TEXT("A newly unlocked quest enters the station list"), SelectQuest(TEXT("Quest_Rifle")));
		TestFalse(TEXT("Rifle is hidden after the gunpowder report"), SelectQuest(TEXT("Quest_OldToolbox")));
		TestFalse(TEXT("Toolbox is hidden after the gunpowder report"), SelectQuest(TEXT("Quest_OldToolbox")));
		Runtime->CompletedQuests.AddUnique(TEXT("Quest_Rifle"));
		Screen->ShowQuestTab();
		TestTrue(TEXT("Rifle is offered after the shotgun report"), SelectQuest(TEXT("Quest_OldToolbox")));
		const FPDNPCMenuBookmark QuestBookmark=Screen->CaptureMenuBookmark();
		TestEqual(TEXT("Quest bookmark retains the inspected quest"),QuestBookmark.OfferId,FName(TEXT("Quest_OldToolbox")));
		TestTrue(TEXT("Toolbox is also offered after the shotgun report"), SelectQuest(TEXT("Quest_OldToolbox")));
		Screen->RestoreMenuBookmark(QuestBookmark);
		TestEqual(TEXT("Returning from journal restores the same quest rather than the first sorted row"),Screen->CaptureMenuBookmark().OfferId,QuestBookmark.OfferId);
		Capture(TEXT("StationActionableQuests.png"));
		NPC->SetData(NPCs, TEXT("NPC_CoreSpecialist"));
		Screen->BindNPCService(*NPC);
		Screen->SetServiceTabs(PDServiceNPCUI::GetTabs(*NPC));
		Screen->ShowServiceTab(EPDServiceTab::Upgrade);
		const auto* Identity = Cast<UCommonTextBlock>(FindNPCWidget(Screen, TEXT("ShopNameText")));
		TestTrue(TEXT("Station research retains the doctor's identity beside the back action"), Identity && Identity->GetText().EqualTo(NPC->GetNameTag()));
	}
	// Render the production station shell at exact sizes as well as exercising the
	// shared service above. Desktop window borders must not change this QA basis.
	if (FApp::CanEverRender())
	{
		auto* Authored = CreateWidget<UPDNPCTradeWidget>(Controller, StationClass);
		Authored->AddToRoot();
		ON_SCOPE_EXIT { Authored->DeactivateWidget(); Authored->RemoveFromRoot(); };
		FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(), TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Authored, false);
		const TSharedRef<SWidget> AuthoredSlate = Authored->TakeWidget();
		// An optional captured scene gives the existing renderer a detailed backdrop
		// for checking blur. It is transient and never imported as a game asset.
		FString BackdropPath;
		TStrongObjectPtr<UTexture2D> SceneBackdrop;
		FSlateBrush SceneBrush;
		if(FParse::Value(FCommandLine::Get(),TEXT("PADOUIBackdrop="),BackdropPath))
		{
			SceneBackdrop.Reset(FImageUtils::ImportFileAsTexture2D(BackdropPath));
			if(TestNotNull(TEXT("Requested scene backdrop loads"),SceneBackdrop.Get()))
			{
				SceneBrush.SetResourceObject(SceneBackdrop.Get());
				SceneBrush.ImageSize=FVector2D(SceneBackdrop->GetSizeX(),SceneBackdrop->GetSizeY());
				SceneBrush.DrawAs=ESlateBrushDrawType::Image;
			}
		}
		Authored->ActivateWidget();
		FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(), TEXT("ServiceResearch"))
			->SetPropertyValue_InContainer(Service, FSoftObjectPtr(Research));
		const auto CaptureAuthored = [&](const TCHAR* File)
		{
			TestTrue(TEXT("Station feedback capture saves"),PDInventoryControlsTests::Capture(AuthoredSlate,File,FVector2D(1920,1080)));
		};
		PDServiceNPCUI::ConfigureScreen(*Authored, *NPC);
		Authored->ShowServiceTab(EPDServiceTab::Upgrade);
		const auto VerifyComposition = [&](FIntPoint Size)
		{
			FWidgetRenderer Renderer(false);
			UTextureRenderTarget2D* Target = nullptr;
			for (int32 Frame = 0; Frame < 3; ++Frame) Target = Renderer.DrawWidget(AuthoredSlate, FVector2D(Size));
			const auto Bounds = [Authored](const UWidget& Widget)
			{
				const FGeometry& Root = Authored->GetCachedGeometry();
				const FGeometry& Geometry = Widget.GetCachedGeometry();
				return FSlateRect(Root.AbsoluteToLocal(Geometry.GetAbsolutePosition()), Root.AbsoluteToLocal(Geometry.LocalToAbsolute(Geometry.GetLocalSize())));
			};
			TArray<UWidget*> All; GatherNPCWidgets(Authored, All);
			TArray<FSlateRect> Circles;
			for (UWidget* Widget : All)
				if (Widget->GetName().StartsWith(TEXT("ResearchOrbit_"))) Circles.Add(Bounds(*Widget));
			TestEqual(TEXT("Every exact-size composition builds all research selectors"), Circles.Num(), ResearchIds.Num());
			if (ResearchIds.Num() == 8)
			{
				const auto* Scroll = Cast<UScrollBox>(FindNPCWidget(Authored, TEXT("ResearchTrackScroll")));
				if (TestNotNull(TEXT("Station board scroll viewport is mounted"), Scroll))
				{
					TestTrue(TEXT("The original eight cards fit without scrolling"), Scroll->GetScrollOffsetOfEnd() <= .01f);
					for (const FSlateRect& Rect : Circles)
						TestTrue(TEXT("The full bottom border of each card fits in the scroll viewport"), Rect.Bottom <= Bounds(*Scroll).Bottom + .01f);
				}
			}
			for (int32 I = 0; I < Circles.Num(); ++I)
			{
				const FSlateRect& Rect = Circles[I];
				if (I < 8) TestTrue(TEXT("Initial board of research selectors stays within the frame"), Rect.Left >= 0 && Rect.Top >= 0 && Rect.Right <= Size.X + 1 && Rect.Bottom <= Size.Y + 1);
				TestTrue(TEXT("Research selectors retain a readable size"), Rect.GetSize().X >= 96.f);
				for (int32 J = I + 1; J < Circles.Num(); ++J)
					TestFalse(TEXT("Research selectors never overlap"), FSlateRect::DoRectanglesIntersect(Rect, Circles[J]));
			}
			const auto* Host = Cast<UVerticalBox>(PDNPCDesigner::FindWidget(Authored, TEXT("PendingPage")));
			const auto* View = Host && Host->GetChildrenCount() ? Cast<UUserWidget>(Host->GetChildAt(0)) : nullptr;
			for (const TCHAR* Name : {TEXT("ResearchPurchase"), TEXT("ResearchStagePicker")})
				if (const UWidget* Widget = View ? View->GetWidgetFromName(Name) : nullptr)
				{
					const FSlateRect Rect = Bounds(*Widget);
					TestTrue(TEXT("Research inspection and purchase controls stay inside the frame"), Rect.Left >= 0 && Rect.Top >= 0 && Rect.Right <= Size.X + 1 && Rect.Bottom <= Size.Y + 1);
				}
			FBufferArchive Bytes;
			const FString File = FPaths::ProjectSavedDir() / TEXT("Automation/NPCProgress") / FString::Printf(TEXT("StationResearch-%dx%d.png"), Size.X, Size.Y);
			TestTrue(TEXT("Exact-size production research capture saves"), Target && FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes) && FFileHelper::SaveArrayToFile(Bytes, *File));
			AddInfo(FString::Printf(TEXT("Production research geometry and capture: %dx%d"), Size.X, Size.Y));
		};
		VerifyComposition(FIntPoint(1920,1080));
		VerifyComposition(FIntPoint(1280,960));
		VerifyComposition(FIntPoint(2560,1080));
		Runtime->UnlockedServices.Remove(TEXT("Research"));
		Authored->ShowServiceTab(EPDServiceTab::Upgrade);
		const auto* ResearchNotice = Cast<UCommonTextBlock>(FindNPCWidget(Authored, TEXT("ResearchNotice")));
		TestTrue(TEXT("Locked research displays the notice in the inspector"), ResearchNotice && ResearchNotice->IsVisible() &&
			ResearchNotice->GetParent() && ResearchNotice->GetParent()->GetFName() == TEXT("ResearchInfoBody"));
		CaptureAuthored(TEXT("StationFeedback-Research-Locked.png"));
		const auto ResearchAnchors = [&]
		{
			TArray<UWidget*> All; GatherNPCWidgets(Authored, All);
			TMap<FName, FSlateRect> Anchors;
			for (const UWidget* Widget : All)
			{
				const FName Name = Widget->GetFName();
				if (Name != TEXT("ResearchBalance") && Name != TEXT("ResearchBoardScale") &&
					!Widget->GetName().StartsWith(TEXT("ResearchOrbit_"))) continue;
				const FGeometry& G = Widget->GetCachedGeometry();
				Anchors.Add(Name, FSlateRect(G.GetAbsolutePosition(), G.LocalToAbsolute(G.GetLocalSize())));
			}
			return Anchors;
		};
		const auto LockedAnchors = ResearchAnchors();
		Runtime->UnlockedServices.AddUnique(TEXT("Research"));
		const auto* BalanceName = Cast<UCommonTextBlock>(FindNPCWidget(Authored, TEXT("ResearchBalance")));
		const auto* BalanceCount = Cast<UCommonTextBlock>(FindNPCWidget(Authored, TEXT("ResearchBalanceCount")));
		const FText InitialName = BalanceName ? BalanceName->GetText() : FText::GetEmpty();
		const FText InitialCount = BalanceCount ? BalanceCount->GetText() : FText::GetEmpty();
		const auto* MaxHealth = Research->FindRow<FPDServiceResearchData>(TEXT("Research_MaxHealth"), TEXT("Research board balance"));
		if (!TestNotNull(TEXT("Production research cost"), MaxHealth)) return false;
		const FGameplayTag RealCostTag = FGameplayTag::RequestGameplayTag(MaxHealth->CostItemId);
		TestTrue(TEXT("Station fixture receives enough cores to change the balance width"), Inventory->ServerCreateInStash(RealCostTag, 12) == EPDItemContainerResult::Success);
		Authored->RefreshServiceTrade();
		Authored->ShowServiceTab(EPDServiceTab::Upgrade);
		TestTrue(TEXT("Unlocking research hides the notice"), ResearchNotice && !ResearchNotice->IsVisible());
		CaptureAuthored(TEXT("StationFeedback-Research-Ready.png"));
		const auto ReadyAnchors = ResearchAnchors();
		TestTrue(TEXT("Core name is independent of the quantity"), BalanceName && BalanceCount && !InitialName.IsEmpty() &&
			BalanceName->GetText().EqualTo(InitialName) && !BalanceCount->GetText().EqualTo(InitialCount));
		TestEqual(TEXT("Core label, board and all selectors measured"), LockedAnchors.Num(), ResearchIds.Num() + 2);
		for (const auto& Anchor : LockedAnchors)
		{
			const FSlateRect* Ready = ReadyAnchors.Find(Anchor.Key);
			TestTrue(FString::Printf(TEXT("%s stays within half a pixel as the notice and quantity change"), *Anchor.Key.ToString()),
				Ready && FMath::IsNearlyEqual(Ready->Left, Anchor.Value.Left, .5f) &&
				FMath::IsNearlyEqual(Ready->Top, Anchor.Value.Top, .5f) &&
				FMath::IsNearlyEqual(Ready->Right, Anchor.Value.Right, .5f) &&
				FMath::IsNearlyEqual(Ready->Bottom, Anchor.Value.Bottom, .5f));
		}
		NPC->SetData(NPCs, TEXT("NPC_Blacksmith"));
		PDServiceNPCUI::ConfigureScreen(*Authored, *NPC);
		Authored->ShowServiceTab(EPDServiceTab::Craft);
		for (FIntPoint Size : {FIntPoint(1920,1080), FIntPoint(1280,960), FIntPoint(2560,1080)})
		{
			FWidgetRenderer Renderer(false);
			UTextureRenderTarget2D* Target = nullptr;
			for (int32 Frame = 0; Frame < 3; ++Frame) Target = Renderer.DrawWidget(AuthoredSlate, FVector2D(Size));
			const auto* Host = Cast<UVerticalBox>(PDNPCDesigner::FindWidget(Authored, TEXT("PendingPage")));
			auto* View = Host && Host->GetChildrenCount() ? Cast<UUserWidget>(Host->GetChildAt(0)) : nullptr;
			if (!TestNotNull(TEXT("Production crafting view"), View)) return false;
			const auto Bounds = [Authored](const UWidget& Widget)
			{
				const auto& Root = Authored->GetCachedGeometry();
				const auto& G = Widget.GetCachedGeometry();
				return FSlateRect(Root.AbsoluteToLocal(G.GetAbsolutePosition()), Root.AbsoluteToLocal(G.LocalToAbsolute(G.GetLocalSize())));
			};
			const UWidget* Action = View->GetWidgetFromName(TEXT("CraftConfirmButton"));
			if (!TestNotNull(TEXT("Craft action exists independently of scroll content"), Action)) return false;
			const FSlateRect ActionBefore = Bounds(*Action);
			TestTrue(TEXT("Craft action stays fully inside each aspect ratio"), ActionBefore.Left >= 0 && ActionBefore.Top >= 0 && ActionBefore.Right <= Size.X+1 && ActionBefore.Bottom <= Size.Y+1);
			const auto* StationHeader = PDNPCDesigner::FindWidget(Authored, TEXT("StationHeaderSurface"));
			const auto* SupplierPortrait = PDNPCDesigner::FindWidget(Authored, TEXT("StationSupplierShortcut"));
			const auto* ResearchPortrait = PDNPCDesigner::FindWidget(Authored, TEXT("StationResearchShortcut"));
			if (StationHeader && SupplierPortrait && ResearchPortrait)
			{
				const FSlateRect Header = Bounds(*StationHeader), First = Bounds(*SupplierPortrait), Last = Bounds(*ResearchPortrait);
				TestTrue(TEXT("NPC shortcuts form a horizontal row just below the station title"), First.Top >= Header.Bottom
					&& First.Top - Header.Bottom <= 32.f && FMath::IsNearlyEqual(First.Top, Last.Top, 1.f)
					&& First.Right < Last.Left && Last.Right <= Header.Right);
			}
			else AddError(TEXT("Production station header and NPC shortcuts must exist"));
			TestTrue(TEXT("Craft action retains a usable pointer target"), ActionBefore.GetSize().X >= 120 && ActionBefore.GetSize().Y >= 40);
			const auto* Recipes = Cast<UPanelWidget>(View->GetWidgetFromName(TEXT("CraftItemSlots")));
			TestTrue(TEXT("Production crafting keeps a real recipe list"), Recipes && Recipes->GetChildrenCount() > 2);
			int32 FirstRowCount = 0;
			if (Recipes && Recipes->GetChildrenCount())
			{
				const float FirstY = Bounds(*Recipes->GetChildAt(0)).Top;
				for (UWidget* Card : Recipes->GetAllChildren())
					if (FMath::IsNearlyEqual(Bounds(*Card).Top, FirstY, 1.f)) ++FirstRowCount;
			}
			TestTrue(TEXT("Craft grid adapts without becoming a single narrow column"), FirstRowCount >= 2);
			if (const auto* Materials = Cast<UPanelWidget>(View->GetWidgetFromName(TEXT("CraftMaterialSlots"))))
				for (UWidget* Child : Materials->GetAllChildren())
					if (const auto* Row = Cast<UUserWidget>(Child))
						for (const TCHAR* Name : {TEXT("MaterialCount"), TEXT("MaterialMissing")})
							if (const UWidget* Count = Row->GetWidgetFromName(Name); Count && Count->IsVisible())
								TestTrue(TEXT("Ingredient counts stay inside the scrollable material column"), Bounds(*Count).Right <= Bounds(*Materials).Right + 1.f);
			for (const TCHAR* Name : {TEXT("CraftInfoScroll"), TEXT("CraftListScroll")})
				if (auto* Scroll = Cast<UScrollBox>(View->GetWidgetFromName(Name))) Scroll->SetScrollOffset(10000.f);
			for (int32 Frame = 0; Frame < 3; ++Frame) Target = Renderer.DrawWidget(AuthoredSlate, FVector2D(Size));
			const FSlateRect ActionAfter = Bounds(*Action);
			TestTrue(TEXT("Scrolling recipes or ingredients never moves the craft action"), FMath::IsNearlyEqual(ActionBefore.Top, ActionAfter.Top, 1.f) && FMath::IsNearlyEqual(ActionBefore.Bottom, ActionAfter.Bottom, 1.f));
			for (const TCHAR* Name : {TEXT("CraftInfoScroll"), TEXT("CraftListScroll")})
				if (auto* Scroll = Cast<UScrollBox>(View->GetWidgetFromName(Name))) Scroll->SetScrollOffset(0.f);
			for (int32 Frame = 0; Frame < 3; ++Frame) Target = Renderer.DrawWidget(AuthoredSlate, FVector2D(Size));
			FBufferArchive Bytes;
			const FString File = FPaths::ProjectSavedDir() / TEXT("Automation/NPCProgress") / FString::Printf(TEXT("StationCraft-%dx%d.png"), Size.X, Size.Y);
			TestTrue(TEXT("Exact-size production craft capture saves"), Target && FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes) && FFileHelper::SaveArrayToFile(Bytes, *File));
		}
		// Verify the enabled presentation with real recipe data in the isolated test
		// inventory. This does not alter any saved player profile or production table.
		const FName Offer = Authored->CaptureMenuBookmark().OfferId;
		for (FName RowId : Service->GetServiceItems()->GetRowNames())
		{
			const auto* Recipe = Service->GetServiceItems()->FindRow<FPDServiceItemData>(RowId, TEXT("Craft presentation"));
			if (!Recipe || Recipe->ItemId.GetTagName() != Offer || Recipe->CraftNPC != FName(TEXT("NPC_Blacksmith"))) continue;
			for (const auto& Ingredient : Recipe->Materials)
				TestTrue(TEXT("Isolated crafting preview receives its real ingredients"), CraftInventory->ServerCreateInStash(Ingredient.ItemId, Ingredient.Count * 2) == EPDItemContainerResult::Success);
			break;
		}
		PDServiceNPCUI::ConfigureScreen(*Authored, *NPC);
		Authored->ShowServiceTab(EPDServiceTab::Craft);
		if (const auto* Host = Cast<UVerticalBox>(PDNPCDesigner::FindWidget(Authored, TEXT("PendingPage"))); Host && Host->GetChildrenCount())
			if (auto* View = Cast<UUserWidget>(Host->GetChildAt(0)))
			{
				const UWidget* Action = View->GetWidgetFromName(TEXT("CraftConfirmButton"));
				TestTrue(TEXT("The production crafting action becomes enabled when its real ingredients are present"), Action && Action->GetIsEnabled());
				FWidgetRenderer Renderer(false);
				UTextureRenderTarget2D* Target = nullptr;
				for (int32 Frame = 0; Frame < 3; ++Frame) Target = Renderer.DrawWidget(AuthoredSlate, FVector2D(1920,1080));
				FBufferArchive Bytes;
				const FString File = FPaths::ProjectSavedDir() / TEXT("Automation/NPCProgress/StationCraft-Ready-1920x1080.png");
				TestTrue(TEXT("Enabled production craft capture saves"), Target && FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes) && FFileHelper::SaveArrayToFile(Bytes, *File));
			}
		NPC->SetData(NPCs, TEXT("NPC_CoreSpecialist"));
		PDServiceNPCUI::ConfigureScreen(*Authored, *NPC);
		Authored->ShowServiceTab(EPDServiceTab::Upgrade);
		if (const UWidget* Backdrop = PDNPCDesigner::FindWidget(Authored, TEXT("CraftBackdropLayer")))
			TestFalse(TEXT("Leaving crafting removes its dedicated backdrop"), Backdrop->IsVisible());
		// A real multi-reward quest must scroll its contents without losing the action.
		NPC->SetData(NPCs, TEXT("NPC_Blacksmith"));
		PDServiceNPCUI::ConfigureScreen(*Authored, *NPC);
		Authored->ShowQuestTab();
		for (FIntPoint Size : {FIntPoint(1920,1080), FIntPoint(1280,960), FIntPoint(2560,1080)})
		{
			FWidgetRenderer Renderer(false);
			UTextureRenderTarget2D* Target = nullptr;
			for (int32 Frame = 0; Frame < 3; ++Frame) Target = Renderer.DrawWidget(AuthoredSlate, FVector2D(Size));
			auto* Action = FindNPCWidget(Authored, TEXT("QuestAction"));
			auto* Scroll = Cast<UScrollBox>(FindNPCWidget(Authored, TEXT("QuestObjectivesScroll")));
			if (!TestNotNull(TEXT("Production quest action"), Action) || !TestNotNull(TEXT("Production quest scroll"), Scroll)) return false;
			const auto Bounds = [Authored](const UWidget& Widget)
			{
				const FGeometry& Root = Authored->GetCachedGeometry();
				const FGeometry& G = Widget.GetCachedGeometry();
				return FSlateRect(Root.AbsoluteToLocal(G.GetAbsolutePosition()), Root.AbsoluteToLocal(G.LocalToAbsolute(G.GetLocalSize())));
			};
			const FSlateRect QuestActionBefore = Bounds(*Action);
			TestTrue(TEXT("Quest action remains visible at every supported ratio"), Action->IsVisible() && QuestActionBefore.Left >= 0 && QuestActionBefore.Top >= 0 && QuestActionBefore.Right <= Size.X + 1 && QuestActionBefore.Bottom <= Size.Y - 64);
			TestTrue(TEXT("Quest action retains a usable pointer target"), QuestActionBefore.GetSize().X >= 120 && QuestActionBefore.GetSize().Y >= 40);
			Scroll->SetScrollOffset(10000.f);
			for (int32 Frame = 0; Frame < 3; ++Frame) Target = Renderer.DrawWidget(AuthoredSlate, FVector2D(Size));
			const FSlateRect QuestActionAfter = Bounds(*Action);
			TestTrue(TEXT("Scrolling quest details never moves its action"), FMath::IsNearlyEqual(QuestActionBefore.Top, QuestActionAfter.Top, 1.f) && FMath::IsNearlyEqual(QuestActionBefore.Bottom, QuestActionAfter.Bottom, 1.f));
			Scroll->SetScrollOffset(0.f);
			for (int32 Frame = 0; Frame < 3; ++Frame) Target = Renderer.DrawWidget(AuthoredSlate, FVector2D(Size));
			FBufferArchive Bytes;
			const FString File = FPaths::ProjectSavedDir() / TEXT("Automation/NPCProgress") / FString::Printf(TEXT("StationQuest-%dx%d.png"), Size.X, Size.Y);
			TestTrue(TEXT("Production quest capture saves"), Target && FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes) && FFileHelper::SaveArrayToFile(Bytes, *File));
		}
		const FName FirstAmmoId(TEXT("Quest_FirstAmmo")), ShotgunId(TEXT("Quest_Rifle")), RifleId(TEXT("Quest_OldToolbox"));
		const auto CompleteOtherAssignedQuests = [&]
		{
			// Isolate this three-weapon sequence from additional quests added to the same NPC.
			for (const FName Id : NPC->GetData()->Quests)
				if (Id != FirstAmmoId && Id != ShotgunId && Id != RifleId && Id != FName(TEXT("Quest_Sniper")))
					Runtime->CompletedQuests.AddUnique(Id);
		};
		Runtime->CompletedQuests = {FirstAmmoId};
		Runtime->AcceptedQuests = {ShotgunId};
		CompleteOtherAssignedQuests();
		const auto SupplyQuestMaterials = [&](const FPDServiceQuestData& Quest)
		{
			for (const auto& Material : Quest.Materials)
			{
				const auto Tag = FGameplayTag::RequestGameplayTag(Material.ItemId);
				TestTrue(TEXT("Fixture receives actual quest materials"), Inventory->ServerCreateInStash(Tag, Material.Count) == EPDItemContainerResult::Success);
			}
		};
		SupplyQuestMaterials(*Shotgun);
		Authored->ShowDialog();
		Authored->ShowQuestTab();
		auto* QuestAction = Cast<UPDButtonBase>(FindNPCWidget(Authored, TEXT("QuestAction")));
		const auto* Title = Cast<UCommonTextBlock>(FindNPCWidget(Authored, TEXT("QuestTitle")));
		const auto* Notice = Cast<UCommonTextBlock>(FindNPCWidget(Authored, TEXT("QuestNotice")));
		if (!TestNotNull(TEXT("Authored quest action"), QuestAction) || !TestNotNull(TEXT("Authored quest title"), Title) ||
			!TestNotNull(TEXT("Authored quest notice"), Notice)) return false;
		TestTrue(TEXT("Shotgun quest is ready to submit"), Title->GetText().EqualTo(QuestTitle(TEXT("Quest_Rifle"))) && QuestAction->GetIsEnabled());
		TestEqual(TEXT("Submitting a quest is labeled as completion"), ButtonText->GetPropertyValue_InContainer(QuestAction).ToString(), FString(TEXT("의뢰 완료")));
		const auto ReadyStyle = FPDUIChromeBindings::ResolveButton(*QuestAction, EPDUIChromeButton::StationPrimary);
		TestTrue(TEXT("A quest ready to report uses the station primary action style"), ReadyStyle && QuestAction->GetStyleCDO() == ReadyStyle.GetDefaultObject());
		const auto* Portrait = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(Authored, TEXT("StationBlacksmithShortcut")));
		const auto* PortraitBadge = Portrait ? Portrait->GetWidgetFromName(TEXT("FX_QuestNotification")) : nullptr;
		TestTrue(TEXT("The blacksmith portrait shows an active report badge"), PortraitBadge && PortraitBadge->IsVisible()
			&& Portrait->GetToolTipText().EqualTo(NSLOCTEXT("PADO.UI", "QuestNotification.Ready", "완료 보고 가능한 의뢰가 있습니다")));
		CaptureAuthored(TEXT("StationFeedback-Quest-Ready.png"));
		QuestAction->OnClicked().Broadcast();
		TestTrue(TEXT("Shotgun submission completes through the real service"), Runtime->CompletedQuests.Contains(ShotgunId));
		const auto* CurrentAfterSubmit = Cast<UPDButtonBase>(FindNPCWidget(Authored,TEXT("QuestFilterAvailable")));
		const auto* HistoryAfterSubmit = Cast<UPDButtonBase>(FindNPCWidget(Authored,TEXT("QuestFilterCompleted")));
		TestTrue(TEXT("Reporting keeps the Current tab selected"), CurrentAfterSubmit && CurrentAfterSubmit->GetSelected()
			&& HistoryAfterSubmit && !HistoryAfterSubmit->GetSelected());
		TestTrue(TEXT("After completion the report remains open with its action collapsed"),
			Title->GetText().EqualTo(QuestTitle(TEXT("Quest_Rifle"))) && !QuestAction->IsVisible());
		CaptureAuthored(TEXT("StationFeedback-Quest-Completed.png"));
		TestTrue(TEXT("A newly unlocked quest can be selected from Current"), SelectQuest(TEXT("Quest_OldToolbox"), Authored));
		TestTrue(TEXT("Selecting a listed quest opens it without implicitly accepting"),
			Title->GetText().EqualTo(QuestTitle(TEXT("Quest_OldToolbox"))) && !Runtime->AcceptedQuests.Contains(RifleId) &&
			ButtonText->GetPropertyValue_InContainer(QuestAction).EqualTo(UPDServiceViewModel::Text(TEXT("Quest.Accept"))));
		const auto AcceptStyle = FPDUIChromeBindings::ResolveButton(*QuestAction, EPDUIChromeButton::QuestAccept);
		TestTrue(TEXT("The explicit accept action uses its authored softer accent"), AcceptStyle && AcceptStyle != ReadyStyle && QuestAction->GetStyleCDO() == AcceptStyle.GetDefaultObject());
		TestTrue(TEXT("Reporting updates the portrait badge to the successor's available state"), PortraitBadge && PortraitBadge->IsVisible()
			&& Portrait->GetToolTipText().EqualTo(NSLOCTEXT("PADO.UI", "QuestNotification.Available", "수락 가능한 의뢰가 있습니다")));
		CaptureAuthored(TEXT("StationFeedback-Quest-Rifle.png"));
		QuestAction->OnClicked().Broadcast();
		TestTrue(TEXT("Rifle acceptance uses the normal service"), Runtime->AcceptedQuests.Contains(RifleId));
		const auto* Rifle = Quests->FindRow<FPDServiceQuestData>(RifleId, TEXT("Station feedback"));
		if (!TestNotNull(TEXT("Rifle quest definition"), Rifle)) return false;
		SupplyQuestMaterials(*Rifle);
		Authored->RefreshServiceTrade();
		QuestAction->OnClicked().Broadcast();
		TestTrue(TEXT("Rifle submission completes through the real service"), Runtime->CompletedQuests.Contains(RifleId));
		const auto ShowsNextLockedQuest = [&]
		{
			const FString Text = Notice->GetText().ToString();
			for(const FName Id:NPC->GetData()->Quests)
			{
				const auto* Definition=Quests->FindRow<FPDServiceQuestData>(Id,TEXT("Locked successor"));
				if(Definition && !Runtime->CompletedQuests.Contains(Id) && !Service->HasQuestPrerequisite(*Definition))
					return Notice->IsVisible() && !Text.Contains(TEXT("\n"))
						&& Text.Contains(UPDServiceViewModel::Text(*Definition->TitleKey.ToString()).ToString());
			}
			return false;
		};
		TestTrue(TEXT("Rifle completion names the next locked quest"), ShowsNextLockedQuest() && !QuestAction->IsVisible());
		CaptureAuthored(TEXT("StationFeedback-Quest-Locked.png"));
		Authored->ShowDialog();
		Authored->ShowQuestTab();
		TestTrue(TEXT("Reopening the tab retains the locked quest notice"), ShowsNextLockedQuest() && !QuestAction->IsVisible());
		CaptureAuthored(TEXT("StationFeedback-Quest-Reopened.png"));
		Runtime->CompletedQuests.AddUnique(TEXT("Quest_Boss_CityHall"));
		Runtime->CompletedQuests.AddUnique(TEXT("Quest_CarcassEliteZombie"));
		Authored->ShowQuestTab();
		TestTrue(TEXT("The rifle and first Carcass reports make the sniper quest actionable"),
			Title->GetText().EqualTo(QuestTitle(TEXT("Quest_Sniper"))) && QuestAction->IsVisible() && QuestAction->GetIsEnabled());
		Runtime->CompletedQuests={TEXT("Quest_FirstAmmo"),TEXT("Quest_BackpackT2")};
		Runtime->AcceptedQuests={TEXT("Quest_Rifle"),TEXT("Quest_OldToolbox"),TEXT("Quest_Sniper")};
		CompleteOtherAssignedQuests();
		for(const FName Id:{FName(TEXT("Quest_Rifle")),FName(TEXT("Quest_OldToolbox")),FName(TEXT("Quest_Sniper"))})
		{
			FPDNPCMenuBookmark Bookmark;Bookmark.ServiceTab=EPDServiceTab::Quest;Bookmark.OfferId=Id;
			Authored->RestoreMenuBookmark(Bookmark);
			const auto* Definition=Quests->FindRow<FPDServiceQuestData>(Id,TEXT("Artwork switching"));
			const auto* BodyText=Cast<UCommonTextBlock>(FindNPCWidget(Authored,TEXT("QuestBriefing")));
			TestTrue(TEXT("NPC briefing uses the same story as the journal"),BodyText && BodyText->GetText().EqualTo(PDQuestPresentation::Story(*Definition,false)));
			CaptureAuthored(*FString::Printf(TEXT("Quest-Artwork-%s.png"),*Id.ToString()));
		}
		TestNull(TEXT("The NPC quest layout has no retired artwork region"), FindNPCWidget(Authored,TEXT("QuestArtworkBounds")));
		TestNull(TEXT("The NPC quest layout has no prerequisite text block"), FindNPCWidget(Authored,TEXT("QuestPrerequisites")));
		auto* CompletedFilter=Cast<UPDButtonBase>(FindNPCWidget(Authored,TEXT("QuestFilterCompleted")));
		auto* CurrentFilter=Cast<UPDButtonBase>(FindNPCWidget(Authored,TEXT("QuestFilterAvailable")));
		auto* QuestList=Cast<UVerticalBox>(FindNPCWidget(Authored,TEXT("QuestList")));
		auto* AvailableList=Cast<UVerticalBox>(FindNPCWidget(Authored,TEXT("QuestAvailableList")));
		if (!TestNotNull(TEXT("Completed quest tab"), CompletedFilter) || !TestNotNull(TEXT("Current quest tab"), CurrentFilter)
			|| !TestNotNull(TEXT("Quest list"), QuestList) || !TestNotNull(TEXT("Available section list"), AvailableList)) return false;
		const auto NativeClick = [&](UPDButtonBase* Button)
		{
			auto* Root = Cast<UButton>(Button->WidgetTree->RootWidget);
			if (TestNotNull(TEXT("Native CommonUI click path"), Root)) Root->OnClicked.Broadcast();
		};
		TestNull(TEXT("The former in-progress tab has been removed"), FindNPCWidget(Authored, TEXT("QuestFilterActive")));
		const auto SavedHistory=Runtime->CompletedQuests;
		NativeClick(CompletedFilter);
		int32 CompletedForNPC = 0;
		for (const FName Id : NPC->GetData()->Quests) if (SavedHistory.Contains(Id)) ++CompletedForNPC;
		TestEqual(TEXT("Completed view contains this NPC's saved history"),QuestList->GetChildrenCount(),CompletedForNPC);
		TestEqual(TEXT("Completed history has no available section rows"), AvailableList->GetChildrenCount(), 0);
		TestTrue(TEXT("Completed detail reads existing saved quest"),Title->GetText().EqualTo(QuestTitle(TEXT("Quest_FirstAmmo"))));
		TestFalse(TEXT("Completed history has no next-quest action"), QuestAction->IsVisible());
		CaptureAuthored(TEXT("Quest-Filter-Completed.png"));
		NativeClick(CurrentFilter);
		NativeClick(CurrentFilter);
		TestEqual(TEXT("Current view lists all three accepted quests"),QuestList->GetChildrenCount(),3);
		TestEqual(TEXT("The available section excludes accepted quests"), AvailableList->GetChildrenCount(), 0);
		TestTrue(TEXT("Only the Current tab remains selected"),CurrentFilter->GetSelected() && !CompletedFilter->GetSelected());
		TestTrue(TEXT("Filtering never rewrites completed history"),Runtime->CompletedQuests==SavedHistory);
		CaptureAuthored(TEXT("Quest-Filter-Current.png"));
		const auto EntryButton=[&](int32 Index)
		{
			auto* Row=Cast<UUserWidget>(QuestList->GetChildAt(Index));
			return Row?Cast<UPDButtonBase>(Row->GetWidgetFromName(TEXT("EntryButton"))):nullptr;
		};
		auto* FirstEntry=EntryButton(0);auto* SecondEntry=EntryButton(1);
		if(!TestNotNull(TEXT("First real quest button"),FirstEntry) || !TestNotNull(TEXT("Second real quest button"),SecondEntry)) return false;
		NativeClick(FirstEntry);NativeClick(FirstEntry);
		TestTrue(TEXT("Clicking the current quest keeps its selected state"),FirstEntry->GetSelected());
		NativeClick(SecondEntry);
		TestTrue(TEXT("Selection highlight moves to the clicked quest"),!FirstEntry->GetSelected() && SecondEntry->GetSelected());
		TestTrue(TEXT("Selected quest uses the same light background as the Current tab"),SecondEntry->GetStyle()
			&& CurrentFilter->GetStyle() && SecondEntry->GetStyle()->SelectedBase.TintColor==CurrentFilter->GetStyle()->SelectedBase.TintColor);
		const auto* SelectedTextStyle=SecondEntry->GetStyle()?SecondEntry->GetStyle()->SelectedTextStyle.GetDefaultObject():nullptr;
		const auto* EntryLabel=Cast<UCommonTextBlock>(SecondEntry->GetWidgetFromName(TEXT("Text_Label")));
		TestTrue(TEXT("Selected quest label uses its authored dark text style"),SelectedTextStyle && EntryLabel
			&& EntryLabel->GetColorAndOpacity().GetSpecifiedColor()==SelectedTextStyle->Color);
		const FText SelectedTitle=Title->GetText();Authored->ShowQuestTab();
		TestTrue(TEXT("Refreshing retains selected quest and its detail"),SecondEntry->GetSelected() && Title->GetText().EqualTo(SelectedTitle));
		{
			auto* RifleOffer = Quests->FindRow<FPDServiceQuestData>(RifleId, TEXT("Consecutive quest acceptance"));
			const TGuardValue<TArray<FPDServiceQuestPrerequisite>> UnlockRifle(RifleOffer->Prerequisites, {});
			const FPDServiceRuntimeState Previous = *Runtime;
			Runtime->AcceptedQuests = {TEXT("Quest_Sniper")};
			Authored->ShowDialog();
			Authored->ShowQuestTab();
			TestEqual(TEXT("Current shows both available offers"), AvailableList->GetChildrenCount(), 2);
			TestEqual(TEXT("Current shows the in-progress quest alongside the offers"), QuestList->GetChildrenCount(), 1);
			CaptureAuthored(TEXT("Quest-Current-Sections.png"));
			TestTrue(TEXT("The first available offer is selected for acceptance"), Title->GetText().EqualTo(QuestTitle(TEXT("Quest_Rifle"))));
			QuestAction->OnClicked().Broadcast();
			TestTrue(TEXT("Acceptance updates the service"), Runtime->AcceptedQuests.Contains(ShotgunId));
			TestTrue(TEXT("Acceptance stays on Current and selects the next offer"),
				CurrentFilter->GetSelected() && Title->GetText().EqualTo(QuestTitle(TEXT("Quest_OldToolbox"))));
			TestEqual(TEXT("The accepted offer moves into In Progress"), QuestList->GetChildrenCount(), 2);
			QuestAction->OnClicked().Broadcast();
			TestTrue(TEXT("The last offer can be accepted immediately"), Runtime->AcceptedQuests.Contains(RifleId));
			TestTrue(TEXT("After accepting the last offer its objectives stay open"),
				CurrentFilter->GetSelected() && Title->GetText().EqualTo(QuestTitle(TEXT("Quest_OldToolbox")))
				&& ButtonText->GetPropertyValue_InContainer(QuestAction).EqualTo(UPDServiceViewModel::Text(
					Service->EvaluateQuest(RifleId).bGoalsMet ? TEXT("Quest.Submit") : TEXT("Quest.Accepted"))));
			TestEqual(TEXT("The available group is empty after both offers are accepted"), AvailableList->GetChildrenCount(), 0);
			*Runtime = Previous;
			Authored->ShowQuestTab();
		}
		auto* Backdrop=FindNPCWidget(Authored,TEXT("StationRightBackdrop"));
		auto* Header=FindNPCWidget(Authored,TEXT("StationHeaderSurface"));
		const auto* BackdropSlot=Backdrop?Cast<UCanvasPanelSlot>(Backdrop->Slot):nullptr;
		const auto* HeaderSlot=Header?Cast<UCanvasPanelSlot>(Header->Slot):nullptr;
		if(!TestNotNull(TEXT("Runtime right backdrop slot"),BackdropSlot) || !TestNotNull(TEXT("Runtime header slot"),HeaderSlot)) return false;
		TestEqual(TEXT("Refreshed right panel starts at the screen top"),BackdropSlot->GetOffsets().Top,0.f);
		TestTrue(TEXT("Right panel draws above the header"),BackdropSlot->GetZOrder()>HeaderSlot->GetZOrder());
		TestTrue(TEXT("Opaque header ends at the NPC area"),HeaderSlot->GetAnchors().Maximum.X<=BackdropSlot->GetAnchors().Minimum.X);
		const auto* BackdropBlur=Cast<UBackgroundBlur>(FindNPCWidget(Authored,TEXT("BackdropBlur")));
		const auto* BackdropTint=Cast<UBorder>(FindNPCWidget(Authored,TEXT("BackdropTint")));
		TestTrue(TEXT("NPC background blurs the scene"),BackdropBlur && BackdropBlur->GetBlurStrength()>0);
		TestTrue(TEXT("NPC tint leaves only a subdued scene behind it"),BackdropTint
			&& BackdropTint->Background.TintColor.GetSpecifiedColor().A>0
			&& BackdropTint->Background.TintColor.GetSpecifiedColor().A<1);
		TestNull(TEXT("The scene has no retired opaque backdrop"), FindNPCWidget(Authored,TEXT("StationScreenEdge")));
		CaptureAuthored(TEXT("Quest-Selected-Highlight.png"));
		const auto TransparencyView=SNew(SOverlay)
			+SOverlay::Slot()[SNew(SColorBlock).Color(FLinearColor(.15f,.25f,.35f,1))]
			+SOverlay::Slot()[AuthoredSlate];
		TestTrue(TEXT("Runtime panel translucency capture"),PDInventoryControlsTests::Capture(TransparencyView,TEXT("Quest-Panel-Layer-Transparency.png"),FVector2D(1920,1080)));
		// Real long briefing and compound objectives must remain tied to the selected ID.
		NPC->SetData(NPCs,TEXT("NPC_CoreSpecialist"));Authored->BindNPCService(*NPC);
		{
			const FPDServiceRuntimeState Previous = *Runtime;
			// 2026-12-04: the park survey was removed; Elio's report before Hunter is now the four-fragment first core request.
			const FName FirstReturnId(TEXT("Quest_FirstReturn")), FirstCoreId(TEXT("Quest_FirstCore")), HunterId(TEXT("Quest_Boss_CityHall"));
			Runtime->CompletedQuests.Remove(HunterId);
			Runtime->CompletedQuests.Remove(FirstCoreId);
			Runtime->AcceptedQuests.Remove(HunterId);
			Runtime->CompletedQuests.AddUnique(FirstReturnId);
			Runtime->AcceptedQuests.Remove(FirstReturnId);
			Runtime->AcceptedQuests.AddUnique(FirstCoreId);
			SupplyQuestMaterials(*Quests->FindRow<FPDServiceQuestData>(FirstCoreId, TEXT("Follow-up UI")));
			Authored->RefreshServiceTrade();
			FPDNPCMenuBookmark Report;
			Report.ServiceTab = EPDServiceTab::Quest;
			Report.OfferId = FirstCoreId;
			Authored->RestoreMenuBookmark(Report);
			TestTrue(TEXT("Elio can receive the four core fragments"),
				Title->GetText().EqualTo(QuestTitle(TEXT("Quest_FirstCore"))) && QuestAction->GetIsEnabled());
			QuestAction->OnClicked().Broadcast();
			TestTrue(TEXT("First core reporting leaves the completed detail open without an action"),
				Runtime->CompletedQuests.Contains(FirstCoreId) && !QuestAction->IsVisible());
			TestTrue(TEXT("Hunter becomes available in Current after reporting the first core"),
				SelectQuest(TEXT("Quest_Boss_CityHall"), Authored));
			const auto* OfferDialogue = Cast<UCommonTextBlock>(FindNPCWidget(Authored, TEXT("QuestDialogue")));
			TestTrue(TEXT("Hunter's newly available detail stays unaccepted until explicitly accepted"),
				Title->GetText().EqualTo(QuestTitle(TEXT("Quest_Boss_CityHall"))) && !Runtime->AcceptedQuests.Contains(HunterId));
			TestTrue(TEXT("Elio's offer line is available before accepting Hunter"),
				OfferDialogue && OfferDialogue->GetText().EqualTo(UPDServiceViewModel::Text(TEXT("Quest.Quest_Boss_CityHall.Accept"))));
			*Runtime = Previous;
		}
		// 2026-12-04: the compound detail moved from the removed park survey to Elio's cave entry (install, then extract).
		Runtime->AcceptedQuests.AddUnique(TEXT("Quest_CarcassCaveEntry"));
		FPDNPCMenuBookmark CompoundBookmark;CompoundBookmark.ServiceTab=EPDServiceTab::Quest;CompoundBookmark.OfferId=TEXT("Quest_CarcassCaveEntry");
		Authored->RestoreMenuBookmark(CompoundBookmark);
		const auto* CompoundDefinition=Quests->FindRow<FPDServiceQuestData>(CompoundBookmark.OfferId,TEXT("Compound UI"));
		const auto* Briefing=Cast<UCommonTextBlock>(FindNPCWidget(Authored,TEXT("QuestBriefing")));
		const auto* Dialogue=Cast<UCommonTextBlock>(FindNPCWidget(Authored,TEXT("QuestDialogue")));
		TestTrue(TEXT("Compound quest title and briefing come from the same ID"),CompoundDefinition && CompoundDefinition->Objectives.Num()>1 && Title->GetText().EqualTo(QuestTitle(TEXT("Quest_CarcassCaveEntry"))) && Briefing && Briefing->GetText().EqualTo(PDQuestPresentation::Story(*CompoundDefinition,false)));
		TestTrue(TEXT("NPC response remains separate from the briefing"),Dialogue && !Dialogue->GetText().EqualTo(Briefing->GetText()));
		CaptureAuthored(TEXT("Quest-Compound-NoArtwork.png"));
		// Exercise the real supplier catalog as well as the legacy trade layout.
		NPC->SetData(NPCs,TEXT("NPC_Supplier"));
		TestTrue(TEXT("Supplier service session opens"),Controller->GetInventoryCommandComponent()->ServerOpenService(NPC));
		PDServiceNPCUI::ConfigureScreen(*Authored,*NPC);
		Authored->ShowTradeTab();Authored->RefreshServiceTrade();
		const auto* ServiceProperty = FindFProperty<FObjectPropertyBase>(UPDNPCTradeWidget::StaticClass(), TEXT("ServiceViewModel"));
		auto* ServiceStatus = Cast<UPDServiceViewModel>(ServiceProperty->GetObjectPropertyValue_InContainer(Authored));
		const auto* StatusLabel = PDNPCDesigner::FindWidget(Authored, TEXT("StatusLabel"));
		const auto* SaveLabel = PDNPCDesigner::FindWidget(Authored, TEXT("SaveLabel"));
		if (TestNotNull(TEXT("Supplier service status model"), ServiceStatus) && StatusLabel && SaveLabel)
		{
			const TGuardValue<FPDServiceResult> Result(ServiceStatus->LastResult, FPDServiceResult());
			const TGuardValue<FText> Status(ServiceStatus->StatusText, UPDServiceViewModel::Text(TEXT("Delivered.Inventory")));
			const TGuardValue<FText> Save(ServiceStatus->SaveText, UPDServiceViewModel::Text(TEXT("Save.Pending")));
			const TGuardValue<bool> Retry(ServiceStatus->bCanRetrySave, false);
			ServiceStatus->LastResult.Code = EPDServiceResultCode::Success;
			ServiceStatus->LastResult.DeliveredTo = EPDServiceDelivery::Inventory;
			Authored->ShowTradeTab();
			TestFalse(TEXT("Routine inventory delivery is hidden in the supplier footer"), StatusLabel->IsVisible());
			TestFalse(TEXT("Routine saving status is hidden in the supplier footer"), SaveLabel->IsVisible());

			ServiceStatus->LastResult.Code = EPDServiceResultCode::NotEnoughMoney;
			ServiceStatus->StatusText = UPDServiceViewModel::Text(TEXT("Reject.NotEnoughMoney"));
			ServiceStatus->SaveText = UPDServiceViewModel::Text(TEXT("Save.Failed"));
			ServiceStatus->bCanRetrySave = true;
			Authored->ShowTradeTab();
			TestTrue(TEXT("Transaction rejection remains visible"), StatusLabel->IsVisible());
			TestTrue(TEXT("Save failure remains visible"), SaveLabel->IsVisible());
		}
		Authored->ShowTradeTab();
		TArray<UWidget*> CatalogWidgets;GatherNPCWidgets(Authored,CatalogWidgets);
		int32 CatalogTiles=0;
		for(UWidget* Widget:CatalogWidgets)
			if(const auto* Tile=Cast<UPDTradeItemButton>(Widget))
			{
				++CatalogTiles;
				TestNull(TEXT("Supplier card contains no second inventory slot"),Tile->GetWidgetFromName(TEXT("ItemVisual")));
				TestNotNull(TEXT("Supplier card retains its direct item icon"),Tile->GetWidgetFromName(TEXT("ItemImage")));
				if (CatalogTiles == 1)
				{
					const auto* Frame = Cast<UBorder>(Tile->GetWidgetFromName(TEXT("ItemPanel")));
					if (TestNotNull(TEXT("Supplier card has a slot surface"), Frame))
						TestEqual(TEXT("Supplier card uses the shared inventory slot fill"), Frame->Background.TintColor.GetSpecifiedColor(),
							FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::Slot, FLinearColor::Transparent, Frame));
				}
			}
		TestTrue(TEXT("Production supplier catalog contains real offers"),CatalogTiles>0);
		if (auto* Trade = Authored->ViewModel.Get())
		{
			const auto& Offers = Trade->Snapshot.Offers;
			const int32 FirstLocked = Offers.IndexOfByPredicate([](const FPDTradeItem& Item) { return Item.bLocked; });
			TestTrue(TEXT("The supplier lists unlocked items first even with no credits"), FirstLocked > 0 && !Offers[0].bAffordable);
			if (Offers.IsValidIndex(FirstLocked))
			{
				for (int32 Index = FirstLocked; Index < Offers.Num(); ++Index)
					TestTrue(TEXT("Locked offers follow the unlocked group"), Offers[Index].bLocked);
				TestEqual(TEXT("The first unlocked offer is selected when the catalog opens"), Trade->SelectedOfferId, Offers[0].EntryId);
				Trade->SelectOffer(Offers[FirstLocked].EntryId);
				const auto* ReasonBand = FindNPCWidget(Authored, TEXT("TradeActionReasonBand"));
				TestTrue(TEXT("Locked offers keep their purchase restriction"), !Trade->CanConfirm());
				TestTrue(TEXT("Locked offers have no quest requirement banner"), ReasonBand && ReasonBand->GetVisibility() == ESlateVisibility::Collapsed);
				CaptureAuthored(TEXT("StationTrade-SingleSlots.png"));
			}
			const auto* Unaffordable = Trade->Snapshot.Offers.FindByPredicate([](const FPDTradeItem& Item)
			{
				return Item.bCanTrade && !Item.bLocked && !Item.bAffordable;
			});
			if (TestNotNull(TEXT("Supplier has an unlocked offer the player cannot afford"), Unaffordable))
			{
				Trade->SelectOffer(Unaffordable->EntryId);
				const auto* Reason = Cast<UCommonTextBlock>(FindNPCWidget(Authored, TEXT("TradeActionReason")));
				TestTrue(TEXT("Affordable-state feedback still distinguishes missing credits"),
					Reason && Reason->IsVisible() && Reason->GetText().EqualTo(UPDServiceViewModel::Text(TEXT("Reject.NotEnoughMoney"))));
				CaptureAuthored(TEXT("StationTrade-Insufficient.png"));
			}
		}
		const TGuardValue<int64> ReviewCredits(Runtime->Money, 1056);
		const TGuardValue<int64> ReviewRevision(Runtime->Revision, Runtime->Revision + 1);
		TestTrue(TEXT("Supplier refreshes with the fixture's review credits"), Authored->RefreshServiceTrade());
		if (auto* Trade = Authored->ViewModel.Get(); TestNotNull(TEXT("Supplier view model"), Trade))
		{
			const auto* AvailableOffer = Trade->Snapshot.Offers.FindByPredicate([](const FPDTradeItem& Item)
			{
				return Item.bCanTrade && Item.AvailableQuantity > 1 && Item.UnitPrice > 0 && Item.UnitPrice <= 528;
			});
			if (TestNotNull(TEXT("Supplier fixture has an unlocked offer with a quantity choice"), AvailableOffer))
				TestTrue(TEXT("Supplier selects an affordable offer"), Trade->SelectOffer(AvailableOffer->EntryId) && Trade->CanConfirm());
		}
		TestTrue(TEXT("Production supplier renders at 720p"),
			PDInventoryControlsTests::Capture(AuthoredSlate, TEXT("StationTrade-1280x720.png"), FVector2D(1280, 720)));
		const auto* Hero = Cast<UImage>(PDNPCDesigner::FindWidget(Authored, TEXT("SelectedImage")));
		const auto* HeroTexture = Hero ? Cast<UTexture2D>(Hero->GetBrush().GetResourceObject()) : nullptr;
		if (TestNotNull(TEXT("Supplier details use the real item icon"), HeroTexture))
		{
			const FVector2D DrawSize = Hero->GetCachedGeometry().GetAbsoluteSize();
			// Detail artwork is cropped to its painted area; the drawn box must keep that cropped aspect.
			const FBox2f UVBox = Hero->GetBrush().GetUVRegion();
			const FVector2f UV = UVBox.GetSize();
			const double SourceAspect = (static_cast<double>(HeroTexture->GetSizeX()) * UV.X) / (HeroTexture->GetSizeY() * UV.Y);
			TestTrue(TEXT("Supplier preserves the source icon aspect ratio at 720p"), DrawSize.Y > 0 &&
				FMath::IsNearlyEqual(DrawSize.X / DrawSize.Y, SourceAspect, 0.02));
			TestTrue(TEXT("Supplier detail artwork is cropped to its painted area"), UV.X * UV.Y < 0.999f);
		}
		const auto* Detail = Cast<UBorder>(PDNPCDesigner::FindWidget(Authored, TEXT("TradeDetailsPanel")));
		if (TestNotNull(TEXT("Supplier details have a reading surface"), Detail))
		{
			TestEqual(TEXT("Supplier details use the shared light panel"), Detail->Background.TintColor.GetSpecifiedColor(),
				FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::LightPanel, FLinearColor::Transparent, Detail));
		}
		for (const FName LabelName : { FName(TEXT("SelectedName")), FName(TEXT("TotalText")), FName(TEXT("QuantityText")) })
		{
			const auto* Label = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(Authored, LabelName));
			if (TestNotNull(LabelName.ToString(), Label))
			{
				TestTrue(TEXT("Supplier keeps this label visible in the review state"), Label->IsVisible());
				TestEqual(TEXT("Supplier labels use the ink paired with the light panel"), Label->GetColorAndOpacity().GetSpecifiedColor(),
					FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::OnLightText, FLinearColor::Transparent, Label));
			}
		}
		if (const auto* Confirm = PDNPCDesigner::FindWidget(Authored, TEXT("ConfirmButton")); TestNotNull(TEXT("Supplier purchase button"), Confirm))
		{
			const FGeometry& Geometry = Confirm->GetCachedGeometry();
			const FVector2D Position = Geometry.GetAbsolutePosition();
			const FVector2D Extent = Position + Geometry.GetAbsoluteSize();
			TestTrue(TEXT("The purchase action fits inside the 720p supplier screen"),
				Geometry.GetLocalSize().Y > 0 && Position.X >= 0 && Position.Y >= 0 && Extent.X <= 1281 && Extent.Y <= 721);
			if (Detail)
			{
				const FGeometry& PanelGeometry = Detail->GetCachedGeometry();
				const FVector2D PanelPosition = PanelGeometry.GetAbsolutePosition();
				const FVector2D PanelExtent = PanelPosition + PanelGeometry.GetAbsoluteSize();
				TestTrue(TEXT("The purchase action stays inside the detail panel"),
					Position.X >= PanelPosition.X && Position.Y >= PanelPosition.Y && Extent.X <= PanelExtent.X + 1 && Extent.Y <= PanelExtent.Y + 1);
			}
		}
		if(SceneBackdrop.IsValid())
		{
			// Use a fresh screen: the previous Slate tree has already been hosted
			// by several virtual windows during the geometry/state captures.
			auto* SceneScreen=CreateWidget<UPDNPCTradeWidget>(Controller,StationClass);
			SceneScreen->AddToRoot();
			ON_SCOPE_EXIT {SceneScreen->DeactivateWidget();SceneScreen->RemoveFromRoot();};
			FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(SceneScreen,false);
			const auto SceneSlate=SceneScreen->TakeWidget();SceneScreen->ActivateWidget();
			PDServiceNPCUI::ConfigureScreen(*SceneScreen,*NPC);
			SceneScreen->ShowTradeTab();SceneScreen->RefreshServiceTrade();
			const auto SceneView=SNew(SOverlay)
				+SOverlay::Slot()[SNew(SImage).Image(&SceneBrush)]
				+SOverlay::Slot()[SceneSlate];
			TestTrue(TEXT("Production NPC blur over a detailed scene capture"),PDInventoryControlsTests::Capture(SceneView,TEXT("StationTrade-SceneBlur.png"),FVector2D(1920,1080)));
		}
	}
	return true;
}
#endif
