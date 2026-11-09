#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif
#include "Map/PDMapData.h"
#include "Core/Raid/PDRaidExtractionPoint.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceRuntimeState.h"
#include "NPC/Service/PDServiceComponent.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "UObject/UnrealType.h"
#include "Tests/PDTestWorldUtils.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/PDUISettings.h"
#include "Components/Button.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDMapQuestTabsTest, "PADO.UI.Map.QuestTabs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDMapQuestTabsTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FPDServiceQuestData::StaticStruct();
	FPDServiceQuestData Row;
	Row.TitleKey = TEXT("Quest.Quest_FirstAmmo.Title");
	FPDServiceQuestItem Material;
	Material.ItemId = TEXT("Item.Id.Material.Gunpowder");
	Material.Count = 5;
	Row.Materials.Add(Material);
	Table->AddRow(TEXT("Active"), Row);
	Row.TitleKey = TEXT("Quest.Quest_FirstCore.Title");
	Table->AddRow(TEXT("Completed"), Row);
	Table->AddRow(TEXT("NotAccepted"), Row);
	FPDServiceRuntimeState State;
	State.AcceptedQuests = {TEXT("Completed"), TEXT("Active"), TEXT("Unknown"), TEXT("Active")};
	State.CompletedQuests = {TEXT("Completed")};
	const TArray<FPDMapQuestEntry> Names = UPDMapQuestPage::BuildQuestEntries(State, Table);
	TestEqual(TEXT("Only accepted, unfinished, defined quests; no duplicates"), Names.Num(), 1);
	if (Names.Num() == 1)
	{
		TestEqual(TEXT("Uses the existing quest title"), Names[0].Title.ToString(), UPDServiceViewModel::Text(TEXT("Quest.Quest_FirstAmmo.Title")).ToString());
		TestEqual(TEXT("The required material is shown below the title"), Names[0].Objectives.Num(), 1);
		if (Names[0].Objectives.Num() == 1)
		{
			const FString Goal = Names[0].Objectives[0].ToString();
			TestTrue(TEXT("Goal includes the existing item name"), Goal.Contains(UPDServiceViewModel::Text(TEXT("Item.Item.Id.Material.Gunpowder")).ToString()));
			TestTrue(TEXT("Goal includes the required quantity"), Goal.Contains(FText::AsNumber(5).ToString()));
		}
	}
	FPDServiceQuestData MultiRow = Row;
	Material.ItemId = TEXT("Item.Id.Material.ScrapMetal");
	Material.Count = 4;
	MultiRow.Materials.Add(Material);
	Table->AddRow(TEXT("MultipleMaterials"), MultiRow);
	FPDServiceRuntimeState MultiState;
	MultiState.AcceptedQuests = {TEXT("MultipleMaterials")};
	const TArray<FPDMapQuestEntry> MultiEntries = UPDMapQuestPage::BuildQuestEntries(MultiState, Table);
	if (TestEqual(TEXT("Multiple-material quest is included"), MultiEntries.Num(), 1))
		TestEqual(TEXT("Every required material has its own goal line"), MultiEntries[0].Objectives.Num(), 2);
	MultiRow.Materials.Reset();
	MultiRow.AcceptLineKey = TEXT("Quest.Quest_FirstCore.Accept");
	Table->AddRow(TEXT("DescriptionGoal"), MultiRow);
	MultiState.AcceptedQuests = {TEXT("DescriptionGoal")};
	const TArray<FPDMapQuestEntry> DescriptionEntries = UPDMapQuestPage::BuildQuestEntries(MultiState, Table);
	if (TestEqual(TEXT("Non-material quest is included"), DescriptionEntries.Num(), 1))
		TestTrue(TEXT("Non-material quest retains its authored instruction"), DescriptionEntries[0].Objectives[0].ToString().Contains(
			UPDServiceViewModel::Text(TEXT("Quest.Quest_FirstCore.Accept")).ToString()));
	TestTrue(TEXT("No quest table is safe"), UPDMapQuestPage::BuildQuestEntries(State, nullptr).IsEmpty());
	TestTrue(TEXT("No accepted quests is empty"), UPDMapQuestPage::BuildQuestEntries(FPDServiceRuntimeState(), Table).IsEmpty());

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("World"), World)) return false;
	APlayerController* Controller = World->SpawnActor<APlayerController>();
	// This lightweight world skips PostInitializeComponents, which normally registers controllers.
	World->AddController(Controller);
	ULocalPlayer* Player = NewObject<ULocalPlayer>(GEngine);
	Player->PlayerController = Controller;
	Controller->Player = Player;
	Controller->SetAsLocalPlayerController();
	UPDServiceComponent* Service = NewObject<UPDServiceComponent>(Controller);
	Controller->AddInstanceComponent(Service);
	Service->RegisterComponent();
	auto* Runtime = FindFProperty<FStructProperty>(UPDServiceComponent::StaticClass(), TEXT("RuntimeState"))->ContainerPtrToValuePtr<FPDServiceRuntimeState>(Service);
	*Runtime = State;
	Runtime->Revision = 1;
	*FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(), TEXT("ServiceQuests"))->ContainerPtrToValuePtr<TSoftObjectPtr<UDataTable>>(Service) = Table;
	auto* Exit = World->SpawnActor<APDRaidExtractionPoint>();
	Exit->ExitId = TEXT("TestExit");
	const auto MapClass = LoadClass<UPDMapScreenWidget>(nullptr, TEXT("/Game/PADO/UI/Map/WBP_MapScreen.WBP_MapScreen_C"));
	if (!TestNotNull(TEXT("Runtime map presentation class"), MapClass)) { PDTestWorldUtils::DestroyTestWorld(World); return false; }
	UPDMapScreenWidget* Screen = CreateWidget<UPDMapScreenWidget>(Controller, MapClass);
	if (!TestNotNull(TEXT("Screen"), Screen)) { PDTestWorldUtils::DestroyTestWorld(World); return false; }
	TestEqual(TEXT("Widget resolves its local owning controller"), Screen->GetOwningPlayer(), Controller);
	const TSharedRef<SWidget> Slate = Screen->TakeWidget();
	TestTrue(TEXT("Map discovers the existing placed extraction point"), Screen->Viewport->ExtractionPoints.Contains(Exit));
	TestNotNull(TEXT("Extraction artwork comes from the map WBP"), Screen->ExtractionMarkerBrush.GetResourceObject());
	TestNotNull(TEXT("Player artwork comes from the map WBP"), Screen->PlayerMarkerBrush.GetResourceObject());
	const FVector2D AuthoredMarkerSize = Screen->ExtractionMarkerBrush.ImageSize;
	Screen->ExtractionMarkerBrush.ImageSize = FVector2D(38,38);
	const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(1600, 900), FSlateLayoutTransform());
	const auto Click = [&](FVector2D Position)
	{
		Screen->NativeOnMouseButtonDown(Geometry, FPointerEvent(0, Position, Position,
			{EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0.f, FModifierKeysState()));
	};
	Screen->Button_QuestTab->OnClicked.Broadcast();
	TestTrue(TEXT("Quest tab works even without a map asset"), Screen->bQuestTab);
	TestEqual(TEXT("Quest tab reads the owning player's accepted quests"), Screen->QuestPage->QuestEntries.Num(), 1);
	Click({800, 450});
	TestFalse(TEXT("Quest list cannot start a map drag"), Screen->Viewport->bDragging);
	const float Zoom = Screen->GetZoom();
	Screen->NativeOnMouseWheel(Geometry, FPointerEvent(0, FVector2D(800, 450), FVector2D(800, 450),
		TSet<FKey>(), EKeys::Invalid, 2.f, FModifierKeysState()));
	TestEqual(TEXT("Quest scrolling does not zoom the map"), Screen->GetZoom(), Zoom);
	Screen->Button_MapTab->OnClicked.Broadcast();
	TestFalse(TEXT("Map tab restores map view"), Screen->bQuestTab);
	TestFalse(TEXT("Tab selection does not start a map drag"), Screen->Viewport->bDragging);
	const UPDMapData* CityMap = LoadObject<UPDMapData>(nullptr, TEXT("/Game/PADO/UI/Map/DA_Map_RuinedCity.DA_Map_RuinedCity"));
	if (TestNotNull(TEXT("Ruined city map data"), CityMap))
	{
		TestTrue(TEXT("City map has valid coordinate calibration"), CityMap->IsValidMap());
		TestTrue(TEXT("Vastatia is displayed with its vertical axis flipped"), CityMap->bFlipVertically);
		TestEqual(TEXT("City map targets the raid level"), CityMap->Level.ToSoftObjectPath().GetLongPackageName(), FString(TEXT("/Game/PADO/Levels/L_RaidJGE")));
		TestNotNull(TEXT("City map image"), CityMap->Image.LoadSynchronous());
#if WITH_EDITOR
		if (UTexture2D* Texture = CityMap->Image.LoadSynchronous()) FTextureCompilingManager::Get().FinishCompilation({Texture});
#endif
		TestTrue(TEXT("City map is registered for runtime lookup"), GetDefault<UPDUISettings>()->Maps.ContainsByPredicate(
			[CityMap](const TSoftObjectPtr<UPDMapData>& Entry) { return Entry.ToSoftObjectPath() == FSoftObjectPath(CityMap); }));
		Screen->Viewport->SetMap(CityMap);
		TestTrue(TEXT("The map brush mirrors the same axis as the calibration"),
			Screen->Viewport->ImageBrush.GetMirroring() == ESlateBrushMirrorType::Vertical);
		FVector2D ExitWorld;
		if (TestTrue(TEXT("Exit image position maps to the same world coordinates"), CityMap->ImageToWorld(FVector2D(CityMap->ImageSize) * .5f, ExitWorld)))
			Exit->SetActorLocation(FVector(ExitWorld,0.f));
		Screen->Viewport->UpdateMapGeometry(FGeometry::MakeRoot(FVector2D(1600,900), FSlateLayoutTransform(1.5f, FVector2D(900,400))));
		TestTrue(TEXT("Map origin is independent of window position and DPI"), Screen->Viewport->ViewOrigin.Equals(FVector2D(0,88), .01));
		TestTrue(TEXT("Map viewport follows its authored stretch anchors"), Screen->Viewport->ViewSize.Equals(FVector2D(1600,724), .01));
	}
	const auto Capture = [&](const TCHAR* Filename)
	{
		if (!FApp::CanEverRender()) return;
		const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/Map");
		IFileManager::Get().MakeDirectory(*Directory, true);
		FWidgetRenderer Renderer(false);
		FBufferArchive Bytes;
		UTextureRenderTarget2D* Target = Renderer.DrawWidget(Slate, FVector2D(1600, 900));
		TestTrue(TEXT("Tab screenshot saved"), Target && FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes)
			&& FFileHelper::SaveArrayToFile(Bytes, *(Directory / Filename)));
	};
	Capture(TEXT("RuinedCityMapScreen.png"));
	TestTrue(TEXT("Map updates preserve artist-edited marker dimensions"), Screen->ExtractionMarkerBrush.ImageSize.Equals(FVector2D(38,38)));
	Screen->ExtractionMarkerBrush.ImageSize = AuthoredMarkerSize;
	Screen->SelectTab(true);
	Capture(TEXT("QuestTab.png"));
	Runtime->AcceptedQuests.Reset();
	++Runtime->Revision;
	Screen->NativeTick(Geometry, 1.f / 60.f);
	TestEqual(TEXT("Tick does not refresh the open quest list"), Screen->QuestPage->QuestEntries.Num(), 1);
	Service->OnRuntimeChanged.Broadcast();
	TestTrue(TEXT("The service notification removes finished quests from the open tab"), Screen->QuestPage->QuestEntries.IsEmpty());
	Capture(TEXT("QuestTabEmpty.png"));
	Screen->SelectTab(false);
	TestFalse(TEXT("The map tab releases the quest notification"), Service->OnRuntimeChanged.IsBoundToObject(Screen->QuestPage.Get()));
	*Runtime = State;
	Screen->SelectTab(true);
	TestEqual(TEXT("Reopening the tab reads the latest state"), Screen->QuestPage->QuestEntries.Num(), 1);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
#endif
