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
	const FPDServiceQuestData* Sniper = Quests->FindRow<FPDServiceQuestData>(TEXT("Quest_Sniper"), TEXT("UI test"));
	TestTrue(TEXT("OR prerequisites preserved"), Sniper && Sniper->PrerequisiteAny.Num() == 2);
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
	NPC->SetData(NPCs, TEXT("NPC_CoreSpecialist"));
	Screen->BindNPCService(*NPC);
	Screen->ShowServiceTab(EPDServiceTab::Upgrade);
	Capture(TEXT("Research.png"));
	TestEqual(TEXT("Viewing research never upgrades it"), Service->GetRuntimeState().ResearchLevels.Num(), 0);
	return true;
}
#endif
