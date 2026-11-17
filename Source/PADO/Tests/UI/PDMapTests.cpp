#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Blueprint/UserWidget.h"
#include "CommonInputSettings.h"
#include "Core/Station/PDStationGameState.h"
#include "Components/SceneComponent.h"
#include "Serialization/BufferArchive.h"
#include <limits>
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/Struct/PDRaidParticipant.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif
#include "Engine/World.h"
#include "GameFramework/GameMode.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "HAL/FileManager.h"
#include "ICommonInputModule.h"
#include "ImageUtils.h"
#include "Map/PDMapData.h"
#include "Map/PDMapPingState.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Slate/WidgetRenderer.h"
#include "Tests/PDTestWorldUtils.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/PDUISettings.h"
#include "UObject/UnrealType.h"

namespace PDMapTests
{
	FPDMapReferencePoint Point(double X, double Y, double U, double V)
	{
		FPDMapReferencePoint Result;
		Result.World = FVector2D(X, Y);
		Result.Pixel = FVector2D(U, V);
		return Result;
	}

	/** 1000×1000 image of the world square ±5000 cm, north (+X) up, east (+Y) right. */
	UPDMapData* MakeNorthUpMap()
	{
		UPDMapData* Map = NewObject<UPDMapData>();
		Map->ImageSize = FIntPoint(1000, 1000);
		Map->ReferencePoints = {Point(5000, -5000, 0, 0), Point(5000, 5000, 1000, 0), Point(-5000, -5000, 0, 1000)};
		return Map;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDMapTransformTest, "PADO.UI.Map.Transform",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDMapTransformTest::RunTest(const FString&)
{
	using namespace PDMapTests;
	const UPDMapData* Map = MakeNorthUpMap();
	FVector2D Pixel;
	FVector2D World;
	TestTrue(TEXT("Three reference points make a map"), Map->IsValidMap());
	TestTrue(TEXT("World centre is the image centre"), Map->WorldToImage({0, 0}, Pixel) && Pixel.Equals({500, 500}, .01));
	TestTrue(TEXT("North is up"), Map->WorldToImage({5000, 0}, Pixel) && Pixel.Equals({500, 0}, .01));
	TestTrue(TEXT("Image back to world"), Map->ImageToWorld({250, 750}, World) && World.Equals({-2500, -2500}, .1));
	TestTrue(TEXT("North points up on the image"), Map->WorldDirectionToImage({1, 0}).Equals({0, -1}, .001));
	TestTrue(TEXT("Inside the image"), Map->ContainsWorld({4900, 4900}));
	TestFalse(TEXT("Outside the image"), Map->ContainsWorld({6000, 0}));
	TestFalse(TEXT("Not a number is outside"), Map->ContainsWorld({NAN, 0}));

	UPDMapData* Flipped = MakeNorthUpMap();
	Flipped->bFlipVertically = true;
	TestTrue(TEXT("Vertical flip keeps X and mirrors Y"), Flipped->WorldToImage({2500, -2500}, Pixel) && Pixel.Equals({250, 750}, .01));
	TestTrue(TEXT("A click on the flipped map returns the same world location"), Flipped->ImageToWorld(Pixel, World) && World.Equals({2500, -2500}, .1));
	TestTrue(TEXT("Vertical flip also reflects the player arrow"), Flipped->WorldDirectionToImage({1, 0}).Equals({0, 1}, .001));
	TestTrue(TEXT("The flipped map covers the same world area"), Flipped->ContainsWorld({4900, 4900}) && !Flipped->ContainsWorld({6000, 0}));

	// 회전·축소된 이미지와 기준점 4곳(최소제곱)도 같은 변환을 만든다.
	UPDMapData* Rotated = NewObject<UPDMapData>();
	Rotated->ImageSize = FIntPoint(2048, 2048);
	const auto ToPixel = [](double X, double Y) { return FVector2D(1024 + .05 * X, 1024 + .05 * Y); };
	for (const FVector2D& Corner : {FVector2D(-10000, -10000), FVector2D(10000, -10000), FVector2D(10000, 10000), FVector2D(-10000, 10000)})
	{
		const FVector2D Rotated90(-Corner.Y, Corner.X);
		Rotated->ReferencePoints.Add(Point(Corner.X, Corner.Y, ToPixel(Rotated90.X, Rotated90.Y).X, ToPixel(Rotated90.X, Rotated90.Y).Y));
	}
	TestTrue(TEXT("Rotated map round trip"), Rotated->WorldToImage({3000, -1200}, Pixel) && Rotated->ImageToWorld(Pixel, World) && World.Equals({3000, -1200}, .5));
	TestTrue(TEXT("Rotation is kept"), Rotated->WorldDirectionToImage({1, 0}).Equals({0, 1}, .001));

	UPDMapData* Line = NewObject<UPDMapData>();
	Line->ReferencePoints = {Point(0, 0, 0, 0), Point(100, 100, 10, 10), Point(200, 200, 20, 20)};
	TestFalse(TEXT("Points on one line are not a map"), Line->IsValidMap());
	UPDMapData* Invalid = MakeNorthUpMap();
	Invalid->ReferencePoints[0].Pixel.X = NAN;
	TestFalse(TEXT("Invalid calibration is rejected"), Invalid->IsValidMap());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDMapBearingTest, "PADO.UI.Map.Bearing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDMapBearingTest::RunTest(const FString&)
{
	float Offset = 0.f;
	float Meters = 0.f;
	PDMapUI::BearingTo(FVector::ZeroVector, 0.f, FVector(1000, 0, 500), Offset, Meters);
	TestTrue(TEXT("Straight ahead, horizontal distance"), FMath::IsNearlyZero(Offset) && FMath::IsNearlyEqual(Meters, 10.f));
	PDMapUI::BearingTo(FVector::ZeroVector, 0.f, FVector(0, 1000, 0), Offset, Meters);
	TestTrue(TEXT("East is on the right"), FMath::IsNearlyEqual(Offset, 90.f, .01f));
	PDMapUI::BearingTo(FVector::ZeroVector, 90.f, FVector(1000, 0, 0), Offset, Meters);
	TestTrue(TEXT("Facing east, north is on the left"), FMath::IsNearlyEqual(Offset, -90.f, .01f));
	PDMapUI::BearingTo(FVector::ZeroVector, 350.f, FVector(1000, 176.327f, 0), Offset, Meters);
	TestTrue(TEXT("Wraps around north"), FMath::IsNearlyEqual(Offset, 20.f, .05f));
	TestEqual(TEXT("Rounded to 10 m"), PDMapUI::DistanceText(123.f).ToString(), TEXT("120m"));
	TestEqual(TEXT("Near pings in metres"), PDMapUI::DistanceText(7.4f).ToString(), TEXT("7m"));
	return true;
}

/** 서버 판정(참가자·지도 범위·교체·취소·정리)과 지도 화면(확대·이동·그리기). */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDMapPingServerTest, "PADO.UI.Map.PingServer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDMapPingServerTest::RunTest(const FString&)
{
	using namespace PDMapTests;
	ICommonInputModule::GetSettings().LoadData();
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDRaidGameState* Raid = World->SpawnActor<APDRaidGameState>();
	World->SetGameState(Raid);
	FNameProperty* MatchState = FindFProperty<FNameProperty>(AGameState::StaticClass(), TEXT("MatchState"));
	MatchState->SetPropertyValue_InContainer(Raid, MatchState::InProgress);
	FGuid& RaidId = *FindFProperty<FStructProperty>(APDRaidGameState::StaticClass(), TEXT("RaidId"))->ContainerPtrToValuePtr<FGuid>(Raid);
	RaidId = FGuid::NewGuid();
	TArray<FPDRaidParticipant>& Participants = *FindFProperty<FArrayProperty>(APDRaidGameState::StaticClass(), TEXT("RaidParticipants"))->ContainerPtrToValuePtr<TArray<FPDRaidParticipant>>(Raid);
	APlayerState* Alpha = World->SpawnActor<APlayerState>();
	APlayerState* Bravo = World->SpawnActor<APlayerState>();
	APlayerState* Outsider = World->SpawnActor<APlayerState>();
	Alpha->SetPlayerName(TEXT("alpha"));
	Bravo->SetPlayerName(TEXT("Bravo"));
	Participants.AddDefaulted_GetRef().PlayerState = Alpha;
	FPDRaidParticipant& BravoEntry = Participants.AddDefaulted_GetRef();
	BravoEntry.PlayerState = Bravo;
	BravoEntry.State = EPDRaidParticipantState::Failed;

	APDMapPingState* State = APDMapPingState::FindOrSpawn(World);
	if (!TestNotNull(TEXT("Ping state spawned on the server"), State)) return false;
	TestTrue(TEXT("Only one ping state per world"), APDMapPingState::FindOrSpawn(World) == State);
	UPDMapData* Map = MakeNorthUpMap();
	State->MapOverride = Map;

	TestTrue(TEXT("Participant pings"), State->SetPing(Alpha, {1000, 1000, 0}) == EPDMapPingResult::Success);
	TestTrue(TEXT("Ping keeps the raid"), State->FindPing(Alpha) && State->FindPing(Alpha)->RaidId == RaidId);
	TestTrue(TEXT("Second ping moves the first"), State->SetPing(Alpha, {2000, 0, 0}) == EPDMapPingResult::Success && State->Pings.Num() == 1
		&& FMath::IsNearlyEqual(State->FindPing(Alpha)->Location.X, 2000.0));
	TestTrue(TEXT("Dead (spectating) participant still pings"), State->SetPing(Bravo, {0, 0, 0}) == EPDMapPingResult::Success);
	TestTrue(TEXT("Non-participant rejected"), State->SetPing(Outsider, {0, 0, 0}) == EPDMapPingResult::NotParticipant);
	TestTrue(TEXT("Outside the map rejected"), State->SetPing(Alpha, {9000, 0, 0}) == EPDMapPingResult::OutsideMap);
	TestTrue(TEXT("Rejected ping keeps the old one"), FMath::IsNearlyEqual(State->FindPing(Alpha)->Location.X, 2000.0));
	TestTrue(TEXT("Bad coordinates rejected"), State->SetPing(Alpha, {NAN, 0, 0}) == EPDMapPingResult::OutsideMap);
	TestTrue(TEXT("Missing map rejected"), APDMapPingState::CanPing(World, Alpha, FVector::ZeroVector, nullptr) == EPDMapPingResult::NoMap);
	TestTrue(TEXT("Clear removes only the owner's ping"), State->ClearPing(Bravo) && !State->FindPing(Bravo) && State->FindPing(Alpha));
	TestFalse(TEXT("Nothing left to clear"), State->ClearPing(Bravo));

	// 색은 참가자 순서, 이니셜은 이름 첫 글자.
	const TArray<FLinearColor>& Colors = GetDefault<UPDUISettings>()->MapPingColors;
	TestTrue(TEXT("Colors follow the participant order"), Colors.Num() >= 2 && PDMapUI::PingColor(World, Alpha) == Colors[0] && PDMapUI::PingColor(World, Bravo) == Colors[1]);
	TestEqual(TEXT("Initial"), PDMapUI::Initial(Alpha).ToString(), TEXT("A"));

	// Cover layout, bounded panning, zoom limit and shared coordinate round trips.
	TestTrue(TEXT("Bravo pings again"), State->SetPing(Bravo, {-3000, 2500, 0}) == EPDMapPingResult::Success);
	UPDMapScreenWidget* Screen = CreateWidget<UPDMapScreenWidget>(World);
	if (!TestNotNull(TEXT("Map screen"), Screen)) return false;
	TSharedRef<SWidget> Slate = Screen->TakeWidget();
	Screen->Viewport->SetMap(Map);
	APawn* TeamPawn = World->SpawnActor<APawn>();
	USceneComponent* TeamRoot = NewObject<USceneComponent>(TeamPawn);
	TeamPawn->SetRootComponent(TeamRoot);
	TeamRoot->RegisterComponent();
	TeamPawn->SetPlayerState(Bravo);
	TeamPawn->SetActorLocation({1000, 2000, 300});
	Raid->RefreshRaidMapPositions();
	TestTrue(TEXT("A failed player does not send a team marker"), Raid->GetRaidMapPositions().IsEmpty());
	BravoEntry.State = EPDRaidParticipantState::Extracting;
	Raid->RefreshRaidMapPositions();
	const auto& TeamPositions = Raid->GetRaidMapPositions();
	if (!TestEqual(TEXT("Only the active participant with a pawn sends a position"), TeamPositions.Num(), 1)) return false;
	const FPDRaidMapPosition TeamPosition = TeamPositions[0];
	TestTrue(TEXT("The server publishes the teammate's world location"), TeamPosition.PlayerState == Bravo && TeamPosition.Location.Equals(TeamPawn->GetActorLocation()));
	FVector2D TeamCenter;
	TestFalse(TEXT("The viewer's own position does not draw a second marker"), Screen->Viewport->ProjectTeammate(TeamPosition, Bravo, TeamCenter));
	const auto CheckProjection = [&](const TCHAR* Message)
	{
		FVector2D Expected;
		TestTrue(Message, Screen->Viewport->WorldToLocal(FVector2D(TeamPosition.Location), Expected) &&
			Screen->Viewport->ProjectTeammate(TeamPosition, Alpha, TeamCenter) && TeamCenter.Equals(Expected, .01));
	};
	CheckProjection(TEXT("Team markers use the ping and extraction transform"));
	const FVector2D Middle = Screen->Viewport->ViewSize * .5f;
	TestTrue(TEXT("Zoom 1 centres the map behind the full window"), Screen->LocalToImage(Middle).Equals({500, 500}, .01));
	const FVector2D TopLeft=Screen->LocalToImage(FVector2D::ZeroVector);
	const FVector2D BottomRight=Screen->LocalToImage(Screen->Viewport->ViewSize);
	TestTrue(TEXT("Cover scale leaves no empty gutters"),TopLeft.X>=-.01&&TopLeft.Y>=-.01&&BottomRight.X<=1000.01&&BottomRight.Y<=1000.01);
	Screen->PanBy({300, 200});
	TestTrue(TEXT("At zoom 1 only the cropped axis can pan"),FMath::IsNearlyEqual(Screen->LocalToImage(Middle).X,500.,.01)&&Screen->LocalToImage(Middle).Y<500.);
	Screen->ZoomAt(Middle + FVector2D(200, 0), 100.f);
	TestTrue(TEXT("Zoom stops at the limit"), FMath::IsNearlyEqual(Screen->GetZoom(), GetDefault<UPDUISettings>()->MapMaxZoom));
	CheckProjection(TEXT("The teammate still uses the common transform after zoom"));
	Screen->PanBy({-100000, -100000});
	const FVector2D Corner = Screen->LocalToImage(Screen->Viewport->ViewSize);
	TestTrue(TEXT("Panning stops at the map edge"), Corner.X <= 1000.01 && Corner.Y <= 1000.01);
	const FVector2D OriginalSize = Screen->Viewport->ViewSize;
	Screen->Viewport->UpdateMapGeometry(FGeometry::MakeRoot(FVector2D(900,1600), FSlateLayoutTransform()));
	const FVector2D ResizedMin = Screen->LocalToImage(Screen->Viewport->ViewOrigin);
	const FVector2D ResizedMax = Screen->LocalToImage(Screen->Viewport->ViewOrigin + Screen->Viewport->ViewSize);
	TestTrue(TEXT("Changing aspect ratio after panning leaves no empty gutters"),
		ResizedMin.X >= -.01 && ResizedMin.Y >= -.01 && ResizedMax.X <= 1000.01 && ResizedMax.Y <= 1000.01);
	Screen->Viewport->UpdateMapGeometry(FGeometry::MakeRoot(OriginalSize, FSlateLayoutTransform()));
	TestTrue(TEXT("Screen and image positions round trip"), Screen->ImageToLocal(Screen->LocalToImage({123, 456})).Equals({123, 456}, .01));
	Screen->ZoomAt(Middle, -100.f);
	TestTrue(TEXT("Zoom out stops at the cover scale"), FMath::IsNearlyEqual(Screen->GetZoom(), 1.f));
	// Exercise actual mouse routing: left drag pans, wheel zooms; losing capture ends the drag.
	const FGeometry Geometry = FGeometry::MakeRoot(Screen->Viewport->ViewSize, FSlateLayoutTransform());
	// Zoom far enough to move both axes of the map.
	const FPointerEvent Wheel(0, Middle, Middle, TSet<FKey>(), EKeys::Invalid, 8.f, FModifierKeysState());
	TestTrue(TEXT("Mouse wheel is consumed by the map"), Screen->NativeOnMouseWheel(Geometry, Wheel).IsEventHandled());
	const FVector2D BeforeDrag = Screen->LocalToImage(Middle);
	const FPointerEvent Down(0, Middle, Middle, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
	TestTrue(TEXT("Left press starts dragging"), Screen->NativeOnMouseButtonDown(Geometry, Down).IsEventHandled());
	const FPointerEvent Move(0, Middle + FVector2D(40, 0), Middle, {EKeys::LeftMouseButton}, EKeys::Invalid, 0.f, FModifierKeysState());
	Screen->NativeOnMouseMove(Geometry, Move);
	TestFalse(TEXT("Left drag moves the view"), Screen->LocalToImage(Middle).Equals(BeforeDrag, .01));
	CheckProjection(TEXT("The teammate stays aligned after dragging"));
	const FPointerEvent Up(0, Middle, Middle, TSet<FKey>(), EKeys::LeftMouseButton, 0.f, FModifierKeysState());
	TestTrue(TEXT("Left release ends dragging"), Screen->NativeOnMouseButtonUp(Geometry, Up).IsEventHandled());
	// UI-only policy and interrupted gestures must survive close/reopen.
	const TOptional<FUIInputConfig> Input = Screen->GetDesiredInputConfig();
	TestTrue(TEXT("Map uses menu-only input without mouse lock"), Input.IsSet()
		&& Input->GetInputMode() == ECommonInputMode::Menu && Input->GetMouseCaptureMode() == EMouseCaptureMode::NoCapture);
	Screen->NativeOnMouseButtonDoubleClick(Geometry, Down);
	TestTrue(TEXT("Double left press still starts a drag"), Screen->Viewport->bDragging);
	const FPointerEvent ShiftedWheel(0, Middle + FVector2D(60, 0), Middle, {EKeys::LeftMouseButton}, EKeys::Invalid, 1.f, FModifierKeysState());
	Screen->NativeOnMouseWheel(Geometry, ShiftedWheel);
	const FVector2D AfterWheel = Screen->LocalToImage(Middle);
	const FPointerEvent StationaryMove(0, Middle + FVector2D(60, 0), Middle + FVector2D(60, 0), {EKeys::LeftMouseButton}, EKeys::Invalid, 0.f, FModifierKeysState());
	Screen->NativeOnMouseMove(Geometry, StationaryMove);
	TestTrue(TEXT("Wheel during drag does not cause a later jump"), Screen->LocalToImage(Middle).Equals(AfterWheel, .01));
	const FPointerEvent ReleasedMove(0, Middle, Middle, TSet<FKey>(), EKeys::Invalid, 0.f, FModifierKeysState());
	Screen->NativeOnMouseMove(Geometry, ReleasedMove);
	TestFalse(TEXT("Missing mouse-up stops drag on the next move"), Screen->Viewport->bDragging);
	Screen->NativeOnMouseButtonDown(Geometry, Down);
	Screen->NativeOnMouseCaptureLost(FCaptureLostEvent(0, 0));
	TestFalse(TEXT("Lost capture stops dragging"), Screen->Viewport->bDragging);
	for (const FKey CloseKey : {GetDefault<UPDUISettings>()->MapKey, EKeys::Tab, EKeys::Escape})
	{
		Screen->ActivateWidget();
		Screen->NativeOnKeyDown(Geometry, FKeyEvent(CloseKey, FModifierKeysState(), 0, true, 0, 0));
		TestTrue(TEXT("Repeated close key does not close the map"), Screen->IsActivated());
		Screen->NativeOnMouseButtonDown(Geometry, Down);
		TestTrue(TEXT("Close key is consumed"), Screen->NativeOnKeyDown(Geometry, FKeyEvent(CloseKey, FModifierKeysState(), 0, false, 0, 0)).IsEventHandled());
		TestFalse(TEXT("Close key deactivates the map"), Screen->IsActivated());
		TestFalse(TEXT("Closing while dragging clears gesture state"), Screen->Viewport->bDragging);
	}
	Screen->ZoomAt(Middle, -100.f);
	if (FApp::CanEverRender())
	{
		const UPDMapData* CapturedMap = LoadObject<UPDMapData>(nullptr, TEXT("/Game/PADO/UI/Map/DA_Map_TestBlockOut.DA_Map_TestBlockOut"));
		if (TestNotNull(TEXT("Temporary raid map data asset"), CapturedMap))
		{
			TestTrue(TEXT("Captured map calibration is valid"), CapturedMap->IsValidMap());
			TestNotNull(TEXT("Captured map texture"), CapturedMap->Image.LoadSynchronous());
#if WITH_EDITOR
			FTextureCompilingManager::Get().FinishCompilation({CapturedMap->Image.LoadSynchronous()});
#endif
			Screen->Viewport->SetMap(CapturedMap);
		}
		FWidgetRenderer Renderer(false);
		UTextureRenderTarget2D* Target = Renderer.DrawWidget(Slate, FVector2D(1600, 900));
		FBufferArchive Bytes;
		if (Target && TestTrue(TEXT("Map screen renders"), FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes)))
		{
			const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/Map");
			IFileManager::Get().MakeDirectory(*Directory, true);
			TestTrue(TEXT("Map screenshot saved"), FFileHelper::SaveArrayToFile(Bytes, *(Directory / TEXT("MapScreen.png"))));
		}
	}

	// 다른 레이드의 핑은 보이지 않고 정리된다.
	TArray<FPDMapPing> Current;
	RaidId = FGuid::NewGuid();
	State->GetCurrentPings(Current);
	TestTrue(TEXT("Pings of another raid are hidden"), Current.IsEmpty());
	State->PruneServer();
	TestTrue(TEXT("Pings of another raid are dropped"), State->Pings.IsEmpty());

	// 나가기·탈출한 사람은 핑이 사라지고 새로 찍을 수 없다.
	TestTrue(TEXT("Alpha pings in the new raid"), State->SetPing(Alpha, {0, 0, 0}) == EPDMapPingResult::Success);
	Participants[0].bLeaving = true;
	State->PruneServer();
	TestFalse(TEXT("Leaving player's ping is dropped"), State->FindPing(Alpha) != nullptr);
	TestTrue(TEXT("Leaving player cannot ping"), State->SetPing(Alpha, {0, 0, 0}) == EPDMapPingResult::NotParticipant);
	Participants[1].State = EPDRaidParticipantState::Extracted;
	Raid->RefreshRaidMapPositions();
	TestTrue(TEXT("A teammate's marker clears after extraction"), Raid->GetRaidMapPositions().IsEmpty());
	TestTrue(TEXT("Extracted player cannot ping"), State->SetPing(Bravo, {0, 0, 0}) == EPDMapPingResult::NotParticipant);
	Participants[0].bLeaving = false;
	TestTrue(TEXT("A ping exists before match end"), State->SetPing(Alpha, {0, 0, 0}) == EPDMapPingResult::Success);
	MatchState->SetPropertyValue_InContainer(Raid, MatchState::WaitingPostMatch);
	TestTrue(TEXT("No pings after the raid"), APDMapPingState::CanPing(World, Alpha, FVector::ZeroVector, Map) == EPDMapPingResult::NotInRaid);
	State->GetCurrentPings(Current);
	TestTrue(TEXT("Finished raid hides existing pings immediately"), Current.IsEmpty());
	State->PruneServer();
	TestTrue(TEXT("Finished raid clears existing pings"), State->Pings.IsEmpty());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationIdentityColorsTest, "PADO.UI.Map.StationIdentityColors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDStationIdentityColorsTest::RunTest(const FString&)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Station color world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Station = World->SpawnActor<APDStationGameState>();
	World->SetGameState(Station);
	auto& Snapshot = *FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
	const auto& Colors = GetDefault<UPDUISettings>()->MapPingColors;
	if (!TestTrue(TEXT("Four identity colors are authored"), Colors.Num() >= 4)) return false;
	TArray<APlayerState*> Players;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		auto* Player = World->SpawnActor<APlayerState>();
		Players.Add(Player);
		Snapshot.Participants.AddDefaulted_GetRef().PlayerState = Player;
		TestTrue(TEXT("Each station participant gets its roster color"), PDMapUI::PingColor(World, Player) == Colors[Index]);
	}
	Station->PlayerArray.Swap(0, 3);
	Snapshot.Participants[0].bLeaving = true;
	for (int32 Index = 0; Index < Players.Num(); ++Index)
		TestTrue(TEXT("Display order and departure status never change identity colors"), PDMapUI::PingColor(World, Players[Index]) == Colors[Index]);
	return true;
}
#endif
