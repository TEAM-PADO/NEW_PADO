#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/PDPlayerController.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/VerticalBox.h"
#include "Core/Station/PDStationGameState.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "NPC/PDServiceNPC.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/Common/PDButtonBase.h"
#include "Blueprint/WidgetTree.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "Slate/SceneViewport.h"
#include "Slate/SGameLayerManager.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/SViewport.h"
#include "Widgets/SOverlay.h"
#include "UObject/UnrealType.h"

/** Real station geometry + service NPCs + the production WBP in one viewport.
 * A transient game instance avoids touching the user's session or saved profile.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNPCCompositionTest, "PADO.UI.NPC.Composition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDNPCCompositionTest::RunTest(const FString&)
{
	if (!FApp::CanEverRender()) { AddError(TEXT("NPC composition capture requires rendering.")); return false; }
	ICommonInputModule::GetSettings().LoadData();
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot(); Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	UPDNPCTradeWidget* Screen = nullptr;
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	const TSharedRef<SViewport> ViewportWidget = SNew(SViewport).RenderDirectlyToWindow(false);
	TSharedPtr<FSceneViewport> Scene = Viewport->CreateViewport(ViewportWidget);
	Viewport->Viewport = Scene.Get();
	Scene->SetInitialSize(FIntPoint(1600,900));
	const TSharedRef<SGameLayerManager> Layers=SNew(SGameLayerManager).SceneViewport(Scene.Get())[ViewportWidget];
	Viewport->SetGameLayerManager(Layers);
	ON_SCOPE_EXIT
	{
		if (Screen) { Screen->DeactivateWidget(); Screen->RemoveFromRoot(); }
		World->EndPlay(EEndPlayReason::Quit);
		Instance->Shutdown();
		Viewport->SetGameLayerManager(nullptr);
		Viewport->Viewport = nullptr; Scene.Reset();
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		Instance->RemoveFromRoot();
	};
	bool bLoaded = false;
	ULevelStreamingDynamic* StationLevel = ULevelStreamingDynamic::LoadLevelInstance(World,
		TEXT("/Game/PADO/Core/Levels/L_Test_StationMap"), FVector::ZeroVector, FRotator::ZeroRotator,
		bLoaded, TEXT("NPCComposition"), {}, true);
	if (!TestTrue(TEXT("Station preview level loads without changing the editor map"), bLoaded && StationLevel)) return false;
	World->FlushLevelStreaming(EFlushLevelStreamingType::Full);
	World->InitializeActorsForPlay(FURL());
	FString Error;
	ULocalPlayer* Player = Instance->CreateLocalPlayer(0, Error, false);
	if (!TestNotNull(TEXT("Preview local player"), Player)) return false;
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	if (!TestNotNull(TEXT("Preview controller"),Controller)) return false;
	Controller->Player = Player; Player->PlayerController = Controller;
	Controller->SetAsLocalPlayerController();
	// Start outside the room so map collision cannot reject the fixture pawn.
	ATPSCharacterBase* Pawn = PDCharacterTestUtils::SpawnPlayerCharacter(World,FVector(0,0,100000));
	if (!TestNotNull(TEXT("Preview pawn"),Pawn)) return false;
	Controller->PlayerState = Pawn->GetPlayerState(); Controller->SetPawn(Pawn);
	Pawn->SetActorHiddenInGame(true);
	if (!Controller->PlayerCameraManager) Controller->SpawnPlayerCameraManager();
	APDStationGameState* State = World->SpawnActor<APDStationGameState>();
	World->SetGameState(State);
	auto* Snapshot = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(State);
	Snapshot->Participants.AddDefaulted_GetRef().PlayerState = Controller->PlayerState;
	FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(), TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(Controller,true);
	APDServiceNPC* NPC = nullptr;
	for (TActorIterator<APDServiceNPC> It(World); It; ++It)
		if (It->GetServiceRole() == EPDServiceNPCRole::Blacksmith) { NPC = *It; break; }
	if (!TestNotNull(TEXT("Actual blacksmith from the station level"), NPC)) return false;
	Pawn->SetActorLocation(NPC->GetActorLocation() + NPC->GetActorForwardVector()*100.f);
	if (!TestTrue(TEXT("Preview uses the real NPC service binding"),Controller->GetInventoryCommandComponent()->ServerOpenService(NPC))) return false;
	UClass* ScreenClass = LoadClass<UPDNPCTradeWidget>(nullptr,TEXT("/Game/PADO/UI/NPC/WBP_NPCTrade.WBP_NPCTrade_C"));
	Screen = CreateWidget<UPDNPCTradeWidget>(Controller,ScreenClass);
	Screen->AddToRoot();
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Screen,false);
	const TSharedRef<SWidget> ScreenSlate = Screen->TakeWidget();
	Screen->ActivateWidget();
	PDServiceNPCUI::ConfigureScreen(*Screen,*NPC);
	// Finish the normal opening blend before evaluating the settled composition.
	Controller->PlayerCameraManager->UpdateCamera(1.f);
	const TSharedRef<SWidget> Composite = SNew(SOverlay)
		+ SOverlay::Slot()[Layers]
		+ SOverlay::Slot()[ScreenSlate];
	const FString Directory = FPaths::ProjectSavedDir()/TEXT("Automation/NPCComposition");
	IFileManager::Get().MakeDirectory(*Directory,true);
	TArray<FString> Metrics;
	const auto Capture = [&](const TCHAR* Mode, FIntPoint Size)
	{
		Scene->SetInitialSize(Size);
		Controller->PlayerCameraManager->UpdateCamera(1.f);
		FWidgetRenderer Renderer(false);
		UTextureRenderTarget2D* Image = nullptr;
		for (int32 Frame=0; Frame<4; ++Frame)
		{
			++GFrameCounter;
			World->SendAllEndOfFrameUpdates();
			Scene->Draw();
			Image = Renderer.DrawWidget(Composite,FVector2D(Size));
		}
		FBufferArchive Bytes;
		const FString File=FString::Printf(TEXT("%s-%dx%d.png"),Mode,Size.X,Size.Y);
		TestTrue(TEXT("Combined game scene and UI capture saves"),Image && FImageUtils::ExportRenderTarget2DAsPNG(Image,Bytes) && FFileHelper::SaveArrayToFile(Bytes,*(Directory/File)));
		const UWidget* Panel=Screen->GetWidgetFromName(TEXT("Border_Window"));
		FVector2D Center;
		Controller->ProjectWorldLocationToScreen(NPC->GetActorLocation()+FVector(0,0,60),Center);
		const FGeometry& RootGeometry=Screen->GetCachedGeometry();
		const FVector2D PanelStart=RootGeometry.AbsoluteToLocal(Panel->GetCachedGeometry().GetAbsolutePosition());
		const FVector2D PanelSize=Panel->GetCachedGeometry().GetLocalSize()*Panel->GetCachedGeometry().Scale/RootGeometry.Scale;
		FVector2D Right;
		const FVector CameraRight=Controller->PlayerCameraManager->GetCameraRotation().RotateVector(FVector::RightVector);
		Controller->ProjectWorldLocationToScreen(NPC->GetActorLocation()+CameraRight*40.f+FVector(0,0,60),Right);
		const float Clearance=PanelStart.X-Right.X;
		const FString Line=FString::Printf(TEXT("%s %dx%d NPC center=(%.1f,%.1f) Panel=(%.1f,%.1f %.1fx%.1f) HorizontalGap=%.1f"),Mode,Size.X,Size.Y,Center.X,Center.Y,PanelStart.X,PanelStart.Y,PanelSize.X,PanelSize.Y,Clearance);
		Metrics.Add(Line); AddInfo(Line);
		TestTrue(TEXT("NPC face is within the frame"),Center.X>24.f && Center.Y>24.f && Center.Y<Size.Y-24.f);
		TestTrue(TEXT("Panel stays inside the frame"),PanelStart.X>=0 && PanelStart.Y>=0 && PanelStart.X+PanelSize.X<=Size.X+1 && PanelStart.Y+PanelSize.Y<=Size.Y+1);
		TestTrue(TEXT("NPC shoulder stays clear of the UI"),Clearance>=16.f);
		if (FCString::Strcmp(Mode,TEXT("Craft"))==0)
		{
			const auto* Host=Cast<UVerticalBox>(Screen->GetWidgetFromName(TEXT("PendingPage")));
			const auto* View=Host && Host->GetChildrenCount() ? Cast<UUserWidget>(Host->GetChildAt(0)) : nullptr;
			const UWidget* Action=View ? View->GetWidgetFromName(TEXT("CraftConfirmButton")) : nullptr;
			const UWidget* Clip=Screen->GetWidgetFromName(TEXT("RecipeScroll"));
			if (TestNotNull(TEXT("Craft action exists"),Action) && TestNotNull(TEXT("Craft content viewport exists"),Clip))
			{
				const FVector2D Bottom=Action->GetCachedGeometry().LocalToAbsolute(Action->GetCachedGeometry().GetLocalSize());
				const FVector2D ClipBottom=Clip->GetCachedGeometry().LocalToAbsolute(Clip->GetCachedGeometry().GetLocalSize());
				TestTrue(TEXT("Craft action is fully visible without scrolling the page"),Bottom.Y<=ClipBottom.Y+1.f);
			}
		}
	};
	Screen->ShowDialog();
	Capture(TEXT("Dialog"),FIntPoint(1600,900));
	Capture(TEXT("Dialog"),FIntPoint(1920,1080));
	Capture(TEXT("Dialog"),FIntPoint(1280,720));
	Screen->ShowServiceTab(EPDServiceTab::Craft);
	Capture(TEXT("Craft"),FIntPoint(1600,900));
	Capture(TEXT("Craft"),FIntPoint(1920,1080));
	Capture(TEXT("Craft"),FIntPoint(1280,720));
	Capture(TEXT("Craft"),FIntPoint(1024,768));
	Screen->ShowQuestTab();
	Capture(TEXT("Quest"),FIntPoint(1920,1080));
	Capture(TEXT("Quest"),FIntPoint(1280,720));
	APDServiceNPC* CoreNPC = nullptr;
	for (TActorIterator<APDServiceNPC> It(World); It; ++It)
		if (It->GetServiceRole() == EPDServiceNPCRole::CoreSpecialist) { CoreNPC = *It; break; }
	if (TestNotNull(TEXT("Actual core specialist from the station level"),CoreNPC))
	{
		Screen->DeactivateWidget();
		NPC = CoreNPC;
		Pawn->SetActorLocation(NPC->GetActorLocation()+NPC->GetActorForwardVector()*100.f);
		TestTrue(TEXT("Core specialist uses the real service binding"),Controller->GetInventoryCommandComponent()->ServerOpenService(NPC));
		Screen->ActivateWidget();
		PDServiceNPCUI::ConfigureScreen(*Screen,*NPC);
		Controller->PlayerCameraManager->UpdateCamera(1.f);
		Screen->ShowServiceTab(EPDServiceTab::CoreCraft);
		Capture(TEXT("CoreCraft"),FIntPoint(1920,1080));
		Screen->ShowServiceTab(EPDServiceTab::Upgrade);
		Capture(TEXT("Research"),FIntPoint(1920,1080));
		Capture(TEXT("Research"),FIntPoint(1280,720));
	}
	FFileHelper::SaveStringArrayToFile(Metrics,*(Directory/TEXT("CompositionMetrics.txt")));
	return true;
}
#endif
