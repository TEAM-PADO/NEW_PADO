#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Character/PDPlayerController.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceItemData.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Core/Station/PDStationGameState.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UI/PDUISettings.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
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
	UClass* WidgetClass = LoadClass<UPDNPCTradeWidget>(nullptr, TEXT("/Game/PADO/UI/NPC/WBP_NPCTrade.WBP_NPCTrade_C"));
	if (!TestNotNull(TEXT("NPC screen class"), WidgetClass)) return false;
	Screen = CreateWidget<UPDNPCTradeWidget>(Controller, WidgetClass);
	Screen->AddToRoot();
	// This offscreen fixture has no Slate input user; back-key routing is covered by the live screen tests.
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(), TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Screen, false);
	const TSharedRef<SWidget> Slate = Screen->TakeWidget();
	Screen->SetServiceTabs({EPDServiceTab::Quest, EPDServiceTab::Upgrade});
	Screen->BindNPCService(*NPC);
	Screen->ShowQuestTab();
	UPDServiceComponent* Service = Controller->FindComponentByClass<UPDServiceComponent>();
	const UDataTable* Quests = Service->GetServiceQuests();
	const UDataTable* Research = Service->GetServiceResearch();
	if (!TestNotNull(TEXT("Real quest definitions"), Quests) || !TestNotNull(TEXT("Real research definitions"), Research)) return false;
	TestEqual(TEXT("All ten planning quests imported"), Quests->GetRowNames().Num(), 10);
	TestEqual(TEXT("All eight research entries imported"), Research->GetRowNames().Num(), 8);
	const FPDServiceQuestData* Shotgun = Quests->FindRow<FPDServiceQuestData>(TEXT("Quest_Shotgun"), TEXT("UI test"));
	TestTrue(TEXT("AND prerequisite imported as one group"), Shotgun && Shotgun->Prerequisites.Num() == 1 && Shotgun->Prerequisites[0].AllOf.Num() == 2);
	const FPDServiceQuestData* Backpack = Quests->FindRow<FPDServiceQuestData>(TEXT("Quest_BackpackT2"), TEXT("UI test"));
	TestTrue(TEXT("OR prerequisite imported as groups"), Backpack && Backpack->Prerequisites.Num() == 2);
	const FPDServiceQuestData* Boss = Quests->FindRow<FPDServiceQuestData>(TEXT("Quest_Boss_CityHall"), TEXT("UI test"));
	TestTrue(TEXT("Accepted prerequisite state imported"), Boss && Boss->Prerequisites.Num() == 3
		&& Boss->Prerequisites[0].AllOf.Num() == 1 && Boss->Prerequisites[0].AllOf[0].State == EPDServiceQuestState::Accepted);
	TArray<UWidget*> Widgets;
	Screen->WidgetTree->GetAllWidgets(Widgets);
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
	const auto Capture = [&](const TCHAR* File)
	{
		if (!FApp::CanEverRender()) return;
		FWidgetRenderer Renderer(false);
		UTextureRenderTarget2D* Target = Renderer.DrawWidget(Slate, FVector2D(1600, 900));
		if (!Target) return;
		Renderer.DrawWidget(Target, Slate, FVector2D(1600, 900), 0.f);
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
		const UWidget* ListHost = Screen->WidgetTree->FindWidget(TEXT("QuestListHost"));
		const UWidget* Detail = Screen->WidgetTree->FindWidget(TEXT("QuestDetail"));
		TestTrue(TEXT("Quest page has a list column and a detail column"), ListHost && Detail && ListHost->GetParent() == Detail->GetParent());
	}
	// 선행 조건 문구: `&` 묶음은 "그리고", 묶음 사이는 "또는", `:Accepted`는 "수락"(통합 #60).
	const auto QuestTitle = [Quests](const TCHAR* Id)
	{
		const FPDServiceQuestData* Row = Quests->FindRow<FPDServiceQuestData>(Id, TEXT("UI test"), false);
		return Row ? UPDServiceViewModel::Text(*Row->TitleKey.ToString()) : FText::GetEmpty();
	};
	const auto SelectQuest = [&](const TCHAR* Id)
	{
		const FString Prefix = QuestTitle(Id).ToString() + TEXT(" ");
		TArray<UWidget*> All;
		Screen->WidgetTree->GetAllWidgets(All);
		for (UWidget* Widget : All)
		{
			UPDButtonBase* Button = Cast<UPDButtonBase>(Widget);
			if (Button && ButtonText->GetPropertyValue_InContainer(Button).ToString().StartsWith(Prefix))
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
		Screen->WidgetTree->GetAllWidgets(All);
		return All.ContainsByPredicate([&Expected](const UWidget* Widget)
		{
			const UCommonTextBlock* Block = Cast<UCommonTextBlock>(Widget);
			return Block && Block->GetText().EqualTo(Expected);
		});
	};
	const FText PrerequisiteFormat = UPDServiceViewModel::Text(TEXT("Quest.Prerequisite"));
	TestTrue(TEXT("Shotgun quest selectable"), SelectQuest(TEXT("Quest_Shotgun")));
	TestTrue(TEXT("AND prerequisite reads 'A and B'"), HasText(FText::Format(PrerequisiteFormat, FText::Join(UPDServiceViewModel::Text(TEXT("Quest.And")),
		TArray<FText>{QuestTitle(TEXT("Quest_FirstCore")), QuestTitle(TEXT("Quest_ArmorT2"))}))));
	Capture(TEXT("QuestPrerequisite.png"));

	// 제작: 해금된 제작법이 위, 잠긴 제작법은 아래에 흐리게 두고 해금 조건(그 물건을 여는 의뢰)을 보인다.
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
	Screen->SetServiceTabs({EPDServiceTab::Craft, EPDServiceTab::Quest, EPDServiceTab::Upgrade});
	Screen->ShowServiceTab(EPDServiceTab::Craft);
	Capture(TEXT("Craft.png"));
	if (const UVerticalBox* Page = Cast<UVerticalBox>(Screen->WidgetTree->FindWidget(TEXT("PendingPage"))))
	{
		TArray<const UVerticalBox*> Recipes;
		for (int32 Index = 0; Index < Page->GetChildrenCount(); ++Index)
			if (const UVerticalBox* Box = Cast<UVerticalBox>(Page->GetChildAt(Index))) Recipes.Add(Box);
		TestEqual(TEXT("Both recipes listed"), Recipes.Num(), 2);
		TestTrue(TEXT("Unlocked recipe comes first at full opacity, locked one is dimmed"), Recipes.Num() == 2
			&& FMath::IsNearlyEqual(Recipes[0]->GetRenderOpacity(), 1.f) && Recipes[1]->GetRenderOpacity() < 1.f);
		bool bCondition = false;
		for (int32 Index = 0; Recipes.Num() == 2 && Index < Recipes[1]->GetChildrenCount(); ++Index)
		{
			const UCommonTextBlock* Text = Cast<UCommonTextBlock>(Recipes[1]->GetChildAt(Index));
			bCondition |= Text && Text->GetText().ToString().Contains(UPDServiceViewModel::Text(TEXT("Quest.Quest_FirstAmmo.Title")).ToString());
		}
		TestTrue(TEXT("Locked recipe names the quest that unlocks it"), bCondition);
	}
	NPC->SetData(NPCs, TEXT("NPC_CoreSpecialist"));
	Screen->BindNPCService(*NPC);
	Screen->ShowServiceTab(EPDServiceTab::Upgrade);
	Capture(TEXT("Research.png"));
	TestEqual(TEXT("Viewing research never upgrades it"), Service->GetRuntimeState().ResearchLevels.Num(), 0);
	// The boss quest belongs to the core specialist.
	Screen->ShowQuestTab();
	TestTrue(TEXT("Boss quest selectable"), SelectQuest(TEXT("Quest_Boss_CityHall")));
	const FText AcceptedFormat = UPDServiceViewModel::Text(TEXT("Quest.RequirementAccepted"));
	TestTrue(TEXT("Accepted OR prerequisite reads 'A accepted or B accepted'"), HasText(FText::Format(PrerequisiteFormat, FText::Join(UPDServiceViewModel::Text(TEXT("Quest.Or")),
		TArray<FText>{FText::Format(AcceptedFormat, QuestTitle(TEXT("Quest_Sniper"))), FText::Format(AcceptedFormat, QuestTitle(TEXT("Quest_ArmorT3"))),
			FText::Format(AcceptedFormat, QuestTitle(TEXT("Quest_BackpackT3")))}))));
	Capture(TEXT("QuestBossPrerequisite.png"));
	return true;
}
#endif
