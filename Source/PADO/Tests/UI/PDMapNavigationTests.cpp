#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "ImageCore.h"
#include "Slate/WidgetRenderer.h"
#include "RenderingThread.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#endif
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "Components/Button.h"
#include "Components/SceneComponent.h"
#include "Core/Raid/PDRaidGameState.h"
#include "GameFramework/GameMode.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Engine/LocalPlayer.h"
#include "Map/PDMapData.h"
#include "Tests/PDTestWorldUtils.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/Map/PDMapStyle.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDMapNavigationTest, "PADO.UI.Map.Navigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDMapNavigationTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	FWorldContext* Context = nullptr;
	auto* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("Navigation world"),World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Controller = World->SpawnActor<APlayerController>();
	World->AddController(Controller);
	auto* Player = NewObject<ULocalPlayer>(GEngine);
	Player->PlayerController = Controller;Controller->Player = Player;Controller->SetAsLocalPlayerController();
	auto* Raid = World->SpawnActor<APDRaidGameState>();
	World->SetGameState(Raid);Raid->SetMatchState(MatchState::InProgress);
	auto* Pawn = World->SpawnActor<APawn>();
	auto* Root = NewObject<USceneComponent>(Pawn);Pawn->SetRootComponent(Root);Root->RegisterComponent();
	Controller->Possess(Pawn);
	if (!TestTrue(TEXT("Focus fixture owns its pawn"),Controller->GetPawn()==Pawn)) return false;
	const auto MapClass = LoadClass<UPDMapScreenWidget>(nullptr,TEXT("/Game/PADO/UI/Map/WBP_MapScreen.WBP_MapScreen_C"));
	if (!TestNotNull(TEXT("Runtime map presentation class"),MapClass)) return false;
	auto* Screen = CreateWidget<UPDMapScreenWidget>(Controller,MapClass);
	if (!TestNotNull(TEXT("Authored map screen"),Screen)) return false;
	const auto Slate = Screen->TakeWidget();
	Screen->ForceLayoutPrepass();
	if (!TestNotNull(TEXT("Map uses a shared authored style"),Screen->GetMapStyle())) return false;
	if (!TestNotNull(TEXT("Current position has visible authored artwork"),Screen->MapStyle->Player.Brush.GetResourceObject())) return false;
	auto* Map = LoadObject<UPDMapData>(nullptr,TEXT("/Game/PADO/UI/Map/DA_Map_RuinedCity.DA_Map_RuinedCity"));
	if (!TestNotNull(TEXT("City map"),Map)) return false;
	Screen->Viewport->SetMap(Map);Screen->RefreshPanelControls();
	const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(1600,900),FSlateLayoutTransform());
	FVector2D PlayerWorld;
	Map->ImageToWorld(FVector2D(Map->ImageSize)*FVector2D(.65,.55),PlayerWorld);
	Pawn->SetActorLocation(FVector(PlayerWorld,100));
	Screen->ActivateWidget();Screen->NativeTick(Geometry,1.f/60.f);
	const auto Capture = [&](const TCHAR* Name, const FVector2D Size)
	{
		FString Directory;
		const bool bExport = FParse::Value(FCommandLine::Get(),TEXT("PDMapNavigationCaptures="),Directory);
		if (!FApp::CanEverRender()) return;
#if WITH_EDITOR
		FAssetCompilingManager::Get().FinishAllCompilation();
#endif
		Screen->UpdateOutsideBlur(FGeometry::MakeRoot(Size,FSlateLayoutTransform()));
		Screen->InvalidateLayoutAndVolatility();
		FWidgetRenderer Renderer(true);
		auto* Target = FWidgetRenderer::CreateTargetFor(Size,TF_Bilinear,false);
		Renderer.DrawWidget(Target,Slate,Size,0.f);FlushRenderingCommands();
		// Authored panel geometry is required for input assertions even without image exports.
		Screen->Viewport->UpdateMapGeometry(Geometry);
		Screen->UpdateOutsideBlur(Geometry);
		if (!bExport) return;
		IFileManager::Get().MakeDirectory(*Directory,true);
		Renderer.DrawWidget(Target,Slate,Size,0.f);FlushRenderingCommands();
		TArray<FColor> Pixels;FReadSurfaceDataFlags Flags(RCM_UNorm);Flags.SetLinearToGamma(false);
		if (!TestTrue(TEXT("Navigation preview pixels readable"),Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels,Flags))) return;
		TArray64<uint8> Bytes;
		const FImageView Image(Pixels.GetData(),FMath::RoundToInt(Size.X),FMath::RoundToInt(Size.Y),EGammaSpace::sRGB);
		TestTrue(TEXT("Navigation preview exported"),FImageUtils::CompressImage(Bytes,TEXT("png"),Image) &&
			FFileHelper::SaveArrayToFile(Bytes,*(Directory/(FString(Name)+TEXT(".png")))));
	};
	Capture(TEXT("PlayerFocus-1920"),{1920,1080});
	const FVector2D Middle = Screen->Viewport->ViewOrigin+Screen->Viewport->ViewSize*.5;
	TestTrue(TEXT("Opening centres on the owning pawn's neighbourhood"),
		Screen->LocalToImage(Middle).Equals(FVector2D(Map->ImageSize)*FVector2D(.65,.55),.01));
	TestTrue(TEXT("Opening shows a closer view than the overview"),Screen->GetZoom()>1.f);
	FVector2D NorthPixel,EastPixel,HerePixel;
	Map->WorldToImage(PlayerWorld,HerePixel);
	Map->WorldToImage(PlayerWorld+FVector2D(100,0),NorthPixel);
	Map->WorldToImage(PlayerWorld+FVector2D(0,100),EastPixel);
	const FVector2D North = Screen->ImageToLocal(NorthPixel)-Screen->ImageToLocal(HerePixel);
	const FVector2D East = Screen->ImageToLocal(EastPixel)-Screen->ImageToLocal(HerePixel);
	TestTrue(TEXT("HUD north (+X) points to the top of the map"),FMath::Abs(North.X)<.01 && North.Y<0);
	TestTrue(TEXT("East (+Y) points right without reflecting the map"),East.X>0 && FMath::Abs(East.Y)<.05);
	TestNotNull(TEXT("Map displays a fixed north indicator"),Screen->GetWidgetFromName(TEXT("Text_North")));
	TestFalse(TEXT("Quests start folded"),Screen->QuestPanel->IsVisible());
	TestFalse(TEXT("Legend starts folded"),Screen->LegendPanel->IsVisible());
	TestTrue(TEXT("Folded quest area accepts map input"),Screen->Viewport->IsInsideMapArea({150,450}));
	TestTrue(TEXT("Folded legend area accepts map input"),Screen->Viewport->IsInsideMapArea({1450,250}));
	const FVector2D Focus = Screen->Viewport->ViewCenter;
	Screen->Button_ToggleQuests->OnClicked.Broadcast();
	Screen->Button_ToggleLegend->OnClicked.Broadcast();
	Screen->Viewport->UpdateMapGeometry(Geometry);
	TestTrue(TEXT("Both panels can be expanded independently"),Screen->QuestPanel->IsVisible() && Screen->LegendPanel->IsVisible());
	Capture(TEXT("ExpandedPanels-1920"),{1920,1080});
	TestFalse(TEXT("Expanded quest area blocks map input"),Screen->Viewport->IsInsideMapArea({150,450}));
	TestFalse(TEXT("Expanded legend area blocks map input"),Screen->Viewport->IsInsideMapArea({1450,250}));
	Screen->Button_ToggleQuests->OnClicked.Broadcast();
	TestTrue(TEXT("Folding quests leaves the legend open"),!Screen->QuestPanel->IsVisible() && Screen->LegendPanel->IsVisible());
	TestTrue(TEXT("Panel controls preserve the current map position"),Screen->Viewport->ViewCenter.Equals(Focus,.01));
	Screen->Button_ToggleLegend->OnClicked.Broadcast();
	Screen->Viewport->UpdateMapGeometry(Geometry);
	const float BeforeWheel = Screen->GetZoom();
	Screen->NativeOnMouseWheel(Geometry,FPointerEvent(0,FVector2D(150,450),FVector2D(150,450),TSet<FKey>(),EKeys::Invalid,1.f,FModifierKeysState()));
	TestTrue(TEXT("Folded quests release wheel input back to the map"),Screen->GetZoom()>BeforeWheel);

	Screen->Button_ShowEntireMap->OnClicked.Broadcast();
	Capture(TEXT("EntireMap-1920"),{1920,1080});
	Capture(TEXT("EntireMap-1280"),{1280,720});
	for (const FVector2D Size : {FVector2D(1600,900),FVector2D(900,1600),FVector2D(2560,1080)})
	{
		Screen->Viewport->UpdateMapGeometry(FGeometry::MakeRoot(Size,FSlateLayoutTransform()));
		FBox2D ImageBounds(ForceInit);
		for (const FVector2D Corner : {FVector2D::ZeroVector,FVector2D(Map->ImageSize.X,0),FVector2D(0,Map->ImageSize.Y),FVector2D(Map->ImageSize)})
			ImageBounds+=Screen->ImageToLocal(Corner);
		const FVector2D Min = ImageBounds.Min, Max = ImageBounds.Max;
		const FVector2D End = Screen->Viewport->ViewOrigin+Screen->Viewport->ViewSize;
		TestTrue(TEXT("Entire map fits without cropping after a resize"),Min.X>=Screen->Viewport->ViewOrigin.X-.01 &&
			Min.Y>=Screen->Viewport->ViewOrigin.Y-.01 && Max.X<=End.X+.01 && Max.Y<=End.Y+.01);
		TestTrue(TEXT("Overview coordinate conversion round trips"),Screen->LocalToImage(Screen->ImageToLocal({100,200})).Equals({100,200},.01));
	}
	Screen->Viewport->UpdateMapGeometry(Geometry);
	Map->ImageToWorld(FVector2D(Map->ImageSize)*FVector2D(.4,.6),PlayerWorld);
	Pawn->SetActorLocation(FVector(PlayerWorld,100));
	Screen->Button_CenterOnPlayer->OnClicked.Broadcast();
	TestTrue(TEXT("My Location uses the player's latest position"),
		Screen->LocalToImage(Middle).Equals(FVector2D(Map->ImageSize)*FVector2D(.4,.6),.01));
	Screen->PanBy({40,20});const FVector2D Panned = Screen->Viewport->ViewCenter;
	Screen->NativeTick(Geometry,1.f/60.f);
	TestTrue(TEXT("Tick leaves the player's manual pan intact"),Screen->Viewport->ViewCenter.Equals(Panned,.01));
	Screen->Button_ToggleQuests->OnClicked.Broadcast();
	Screen->DeactivateWidget();Screen->ActivateWidget();Screen->NativeTick(Geometry,1.f/60.f);
	TestTrue(TEXT("Reopening restores player focus and folded panels"),!Screen->QuestPanel->IsVisible() && !Screen->LegendPanel->IsVisible() &&
		Screen->LocalToImage(Middle).Equals(FVector2D(Map->ImageSize)*FVector2D(.4,.6),.01));
	Map->ImageToWorld({2.,2.},PlayerWorld);Pawn->SetActorLocation(FVector(PlayerWorld,100));
	Screen->Button_CenterOnPlayer->OnClicked.Broadcast();
	const FVector2D Marker = Screen->ImageToLocal({2.,2.});
	TestTrue(TEXT("Player near the map edge stays visible"),FBox2D(Screen->Viewport->ViewOrigin,Screen->Viewport->ViewOrigin+Screen->Viewport->ViewSize).IsInsideOrOn(Marker));
	Screen->Viewport->SetMap(nullptr);Screen->RefreshPanelControls();
	TestFalse(TEXT("My Location is disabled without a map"),Screen->Button_CenterOnPlayer->GetIsEnabled());
	TestFalse(TEXT("Entire Map is disabled without a map"),Screen->Button_ShowEntireMap->GetIsEnabled());
	Screen->DeactivateWidget();
	return true;
}
#endif
