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
	const FVector2D InitialPlayerPixel = FVector2D(Map->ImageSize)*FVector2D(.55,.55);
	FVector2D PlayerWorld;
	Map->ImageToWorld(InitialPlayerPixel,PlayerWorld);
	Pawn->SetActorLocation(FVector(PlayerWorld,100));
	Screen->ActivateWidget();Screen->NativeTick(Geometry,1.f/60.f);
	const auto Capture = [&](const TCHAR* Name, const FVector2D Size)
	{
		FString Directory;
		const bool bExport = FParse::Value(FCommandLine::Get(),TEXT("PDMapNavigationCaptures="),Directory);
		if (!FApp::CanEverRender()) return;
		// Each capture paints the map at its own size. Restore the input fixture's geometry after the final paint.
		ON_SCOPE_EXIT
		{
			Screen->Viewport->UpdateMapGeometry(Geometry);
			Screen->UpdateOutsideBlur(Geometry);
		};
#if WITH_EDITOR
		FAssetCompilingManager::Get().FinishAllCompilation();
#endif
		Screen->UpdateOutsideBlur(FGeometry::MakeRoot(Size,FSlateLayoutTransform()));
		Screen->InvalidateLayoutAndVolatility();
		FWidgetRenderer Renderer(true);
		auto* Target = FWidgetRenderer::CreateTargetFor(Size,TF_Bilinear,false);
		Renderer.DrawWidget(Target,Slate,Size,0.f);FlushRenderingCommands();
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
	Capture(TEXT("Opening-1920"),{1920,1080});
	const auto CenterPixel = [&]
	{
		return Screen->LocalToImage(Screen->Viewport->ViewOrigin+Screen->Viewport->ViewSize*.5);
	};
	TestTrue(TEXT("The first opening shows the entire map"),Screen->Viewport->bFitWholeMap && Screen->GetZoom()==1.f);
	{
		const FVector2D PlayerLocal = Screen->ImageToLocal(InitialPlayerPixel);
		TestTrue(TEXT("My position is inside the opening view"),
			FBox2D(Screen->Viewport->ViewOrigin,Screen->Viewport->ViewOrigin+Screen->Viewport->ViewSize).IsInsideOrOn(PlayerLocal));
		TestTrue(TEXT("Opening rings my position"),Screen->Viewport->PlayerHighlightStart>=0.0);
	}
	Screen->Viewport->bFitWholeMap = false;
	Screen->Viewport->FocusOnPlayer(1.25f);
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
	const FVector2D Focus = Screen->Viewport->ViewCenter;
	Screen->Button_ToggleQuests->OnClicked.Broadcast();
	Screen->Button_ToggleLegend->OnClicked.Broadcast();
	Screen->Viewport->UpdateMapGeometry(Geometry);
	TestTrue(TEXT("Both panels can be expanded independently"),Screen->QuestPanel->IsVisible() && Screen->LegendPanel->IsVisible());
	Capture(TEXT("ExpandedPanels-1920"),{1920,1080});
	FBox2D QuestBounds(ForceInit), LegendBounds(ForceInit);
	if (!TestTrue(TEXT("Both overlays resolve at the input fixture size"),
		Screen->ResolveCanvasArea(Screen->QuestPanel,Geometry,QuestBounds) &&
		Screen->ResolveCanvasArea(Screen->LegendPanel,Geometry,LegendBounds))) return false;
	const FVector2D QuestPoint = QuestBounds.GetCenter();
	const FVector2D LegendPoint = LegendBounds.GetCenter();
	TestFalse(TEXT("Expanded quest area blocks map input"),Screen->Viewport->IsInsideMapArea(QuestPoint));
	TestFalse(TEXT("Expanded legend area blocks map input"),Screen->Viewport->IsInsideMapArea(LegendPoint));
	Screen->Button_ToggleQuests->OnClicked.Broadcast();
	TestTrue(TEXT("Folding quests leaves the legend open"),!Screen->QuestPanel->IsVisible() && Screen->LegendPanel->IsVisible());
	TestTrue(TEXT("Panel controls preserve the current map position"),Screen->Viewport->ViewCenter.Equals(Focus,.01));
	Screen->Button_ToggleLegend->OnClicked.Broadcast();
	Screen->Viewport->UpdateMapGeometry(Geometry);
	TestTrue(TEXT("Folded quest area accepts map input"),Screen->Viewport->IsInsideMapArea(QuestPoint));
	TestTrue(TEXT("Folded legend area accepts map input"),Screen->Viewport->IsInsideMapArea(LegendPoint));
	const float BeforeWheel = Screen->GetZoom();
	Screen->NativeOnMouseWheel(Geometry,FPointerEvent(0,QuestPoint,QuestPoint,TSet<FKey>(),EKeys::Invalid,1.f,FModifierKeysState()));
	TestTrue(TEXT("Folded quests release wheel input back to the map"),Screen->GetZoom()>BeforeWheel);
	const float ManualZoom = Screen->GetZoom();
	const FVector2D MovedPlayerPixel = FVector2D(Map->ImageSize)*FVector2D(.45,.55);
	Map->ImageToWorld(MovedPlayerPixel,PlayerWorld);
	Pawn->SetActorLocation(FVector(PlayerWorld,100));
	Screen->Button_CenterOnPlayer->OnClicked.Broadcast();
	TestTrue(TEXT("My Location uses the player's latest position"),CenterPixel().Equals(MovedPlayerPixel,.01));
	TestEqual(TEXT("My Location preserves the player's manual zoom"),Screen->GetZoom(),ManualZoom);
	Screen->PanBy({40,20});
	const FVector2D Panned = Screen->Viewport->ViewCenter;
	TestFalse(TEXT("Manual pan moves away from the latest player position"),Panned.Equals(MovedPlayerPixel,.01));
	Screen->NativeTick(Geometry,1.f/60.f);
	TestTrue(TEXT("Tick leaves the player's manual pan intact"),Screen->Viewport->ViewCenter.Equals(Panned,.01));

	Screen->Button_ShowEntireMap->OnClicked.Broadcast();
	const float OverviewScale = Screen->Viewport->GetScale();
	Screen->Button_CenterOnPlayer->OnClicked.Broadcast();
	TestEqual(TEXT("My Location preserves the overview scale"),Screen->Viewport->GetScale(),OverviewScale);
	Capture(TEXT("EntireMap-1920"),{1920,1080});
	Capture(TEXT("EntireMap-1280"),{1280,720});
	// 전체 지도 화면에서도 지도 모서리가 화면 가운데에 올 때까지 끌 수 있다.
	Screen->Button_ShowEntireMap->OnClicked.Broadcast();
	Screen->PanBy({-100000,-100000});
	{
		const FVector2D Moved = Screen->Viewport->ViewCenter-FVector2D(Map->ImageSize)*.5;
		TestTrue(TEXT("The entire-map view can be dragged far from the map centre"),
			FMath::Abs(Moved.X)>Map->ImageSize.X*.3 || FMath::Abs(Moved.Y)>Map->ImageSize.Y*.3);
	}
	Screen->Button_ShowEntireMap->OnClicked.Broadcast();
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
	Screen->Button_ToggleQuests->OnClicked.Broadcast();
	Screen->ZoomAt(Screen->Viewport->ViewOrigin+Screen->Viewport->ViewSize*.5,2.f);
	const FVector2D ClosedCenter = Screen->Viewport->ViewCenter;
	const float ClosedZoom = Screen->GetZoom();
	const bool bClosedFit = Screen->Viewport->bFitWholeMap;
	Screen->DeactivateWidget();
	Screen->Viewport->SetMap(Map);
	Screen->ActivateWidget();Screen->NativeTick(Geometry,1.f/60.f);
	TestTrue(TEXT("Reopening folds both panels"),!Screen->QuestPanel->IsVisible() && !Screen->LegendPanel->IsVisible());
	TestTrue(TEXT("Reopening continues from the last view"),Screen->Viewport->ViewCenter.Equals(ClosedCenter,.01) &&
		Screen->GetZoom()==ClosedZoom && Screen->Viewport->bFitWholeMap==bClosedFit);
	Screen->DeactivateWidget();
	if (TestTrue(TEXT("Closing saves the view"),Screen->Viewport->SavedView.IsSet())) Screen->Viewport->SavedView->World = nullptr;
	Screen->ActivateWidget();Screen->NativeTick(Geometry,1.f/60.f);
	TestTrue(TEXT("A new raid opens on the entire map again"),Screen->Viewport->bFitWholeMap && Screen->GetZoom()==1.f);
	Screen->Viewport->bFitWholeMap = false;
	Screen->Viewport->FocusOnPlayer(1.25f);
	Map->ImageToWorld({2.,2.},PlayerWorld);Pawn->SetActorLocation(FVector(PlayerWorld,100));
	Screen->Button_CenterOnPlayer->OnClicked.Broadcast();
	const FVector2D Marker = Screen->ImageToLocal({2.,2.});
	TestTrue(TEXT("Player near the map edge is centred"),Marker.Equals(Screen->Viewport->ViewOrigin+Screen->Viewport->ViewSize*.5f,.01));
	Screen->Viewport->SetMap(nullptr);Screen->RefreshPanelControls();
	TestFalse(TEXT("My Location is disabled without a map"),Screen->Button_CenterOnPlayer->GetIsEnabled());
	TestFalse(TEXT("Entire Map is disabled without a map"),Screen->Button_ShowEntireMap->GetIsEnabled());
	Screen->DeactivateWidget();
	return true;
}
#endif
