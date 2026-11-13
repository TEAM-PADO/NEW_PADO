#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/FileManager.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"
#include "ImageCore.h"
#include "RenderingThread.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/NativeWidgetHost.h"
#include "Components/BackgroundBlur.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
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
	TestFalse(TEXT("Missing inventory is unknown, not zero progress"), Names[0].Details[0].bHasBagCount);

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
	Controller->PlayerState=World->SpawnActor<APlayerState>();
	auto* Inventory=NewObject<UPDInventoryComponent>(Controller->PlayerState);
	Controller->PlayerState->AddInstanceComponent(Inventory); Inventory->RegisterComponent();
	auto* Bag=FindFProperty<FStructProperty>(UPDInventoryComponent::StaticClass(),TEXT("State"))->ContainerPtrToValuePtr<FPDInventoryReplicatedState>(Inventory);
	Bag->Container=FPDItemContainer(8,0.f); Bag->Stash=FPDItemContainer(8,0.f);
	auto* Catalog=NewObject<UPDItemCatalog>(); TArray<UPDItemDefinition*> Definitions;
	const auto Gunpowder=FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Material.Gunpowder"));
	for (const auto Id : {Gunpowder,FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Material.ScrapMetal"))})
	{
		auto* Definition=NewObject<UPDItemDefinition>();Definition->ItemId=Id;Definition->MaxStackSize=100;Definitions.Add(Definition);
	}
	FString CatalogError; TestTrue(TEXT("Real item tags for bag fixture"),Catalog->Initialize(Definitions,CatalogError));
	Inventory->SetCatalogOverride(Catalog);
	Bag->Stash.TryAddAll(FPDItemInstance::MakeNew(Gunpowder,20),*Catalog);
	const auto Zero=UPDMapQuestPage::BuildQuestEntries(State,Table,Inventory);
	TestTrue(TEXT("Known empty bag is zero, even with twenty in the stash"),Zero[0].Details[0].bHasBagCount && Zero[0].Details[0].BagCount==0);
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
	TestNotNull(TEXT("Quest section has a plain text heading"),Cast<UCommonTextBlock>(Screen->GetWidgetFromName(TEXT("Text_QuestHeading"))));
	for (const TCHAR* Name : {TEXT("Button_MapTab"),TEXT("Button_QuestTab"),TEXT("Text_MapTitle"),TEXT("Text_QuestToggleHint"),TEXT("Text_BagHint")})
		TestNull(FString(TEXT("Removed redundant control/copy: "))+Name,Screen->GetWidgetFromName(Name));
	TestEqual(TEXT("Visible quest panel reads the owning player's accepted quests"), Screen->QuestPage->QuestEntries.Num(), 1);
	Click({800, 450});
	TestTrue(TEXT("Central map can drag while the quest panel is focused"), Screen->Viewport->bDragging);
	Screen->Viewport->CancelDrag();
	Click({150,450});
	TestFalse(TEXT("Quest panel cannot start a map drag"), Screen->Viewport->bDragging);
	const float Zoom = Screen->GetZoom();
	Screen->NativeOnMouseWheel(Geometry, FPointerEvent(0, FVector2D(150, 450), FVector2D(150, 450),
		TSet<FKey>(), EKeys::Invalid, 2.f, FModifierKeysState()));
	TestEqual(TEXT("Quest panel scrolling does not zoom the map"), Screen->GetZoom(), Zoom);
	TestEqual(TEXT("The map stays visible alongside quests"),Screen->BodySwitcher->GetActiveWidgetIndex(),0);
	TestNotNull(TEXT("Map paints as a child below the overlay panels"),Cast<UNativeWidgetHost>(Screen->GetWidgetFromName(TEXT("MapDrawing"))));
	TestEqual(TEXT("Map and quests share the same window canvas"),Screen->BodySwitcher->GetParent(),Screen->QuestPanel->GetParent());
	TestEqual(TEXT("Legend shares the same window canvas"),Screen->GetWidgetFromName(TEXT("LegendPanel"))->GetParent(),Screen->QuestPanel->GetParent());
	Screen->Viewport->UpdateMapGeometry(Geometry);
	TestFalse(TEXT("Legend excludes map clicks"),Screen->Viewport->IsInsideMapArea({1450,170}));
	Click({1450,170});TestFalse(TEXT("Legend cannot start map dragging"),Screen->Viewport->bDragging);
	Click({1450,730});TestTrue(TEXT("Space below the compact legend belongs to the map"),Screen->Viewport->bDragging);Screen->Viewport->CancelDrag();
	const UPDMapData* CityMap = LoadObject<UPDMapData>(nullptr, TEXT("/Game/PADO/UI/Map/DA_Map_RuinedCity.DA_Map_RuinedCity"));
	if (TestNotNull(TEXT("Ruined city map data"), CityMap))
	{
		TestTrue(TEXT("City map has valid coordinate calibration"), CityMap->IsValidMap());
		TestTrue(TEXT("Latest lit city capture uses a landscape composition"),CityMap->ImageSize.X>CityMap->ImageSize.Y*1.3);
		for (const auto& Reference : CityMap->ReferencePoints)
		{
			FVector2D Pixel,WorldPoint;
			TestTrue(TEXT("Recaptured reference points round trip in world space"),CityMap->WorldToImage(Reference.World,Pixel)&&CityMap->ImageToWorld(Pixel,WorldPoint)&&WorldPoint.Equals(Reference.World,.01));
			const FVector2D Expected(Reference.Pixel.X,CityMap->bFlipVertically ? CityMap->ImageSize.Y-Reference.Pixel.Y : Reference.Pixel.Y);
			TestTrue(TEXT("World projection agrees with the authored capture pixels"),Pixel.Equals(Expected,2.));
		}
		TestEqual(TEXT("City map targets the raid level"), CityMap->Level.ToSoftObjectPath().GetLongPackageName(), FString(TEXT("/Game/PADO/Levels/L_RaidJGE")));
		TestNotNull(TEXT("City map image"), CityMap->Image.LoadSynchronous());
		TestTrue(TEXT("City map is registered for runtime lookup"), GetDefault<UPDUISettings>()->Maps.ContainsByPredicate(
			[CityMap](const TSoftObjectPtr<UPDMapData>& Entry) { return Entry.ToSoftObjectPath() == FSoftObjectPath(CityMap); }));
		Screen->Viewport->SetMap(CityMap);
		TestTrue(TEXT("The map brush uses the capture calibration's vertical orientation"),
			Screen->Viewport->ImageBrush.GetMirroring() == (CityMap->bFlipVertically ? ESlateBrushMirrorType::Vertical : ESlateBrushMirrorType::NoMirror));
		FVector2D ExitWorld;
		if (TestTrue(TEXT("Exit image position maps to the same world coordinates"), CityMap->ImageToWorld(FVector2D(CityMap->ImageSize) * .5f, ExitWorld)))
			Exit->SetActorLocation(FVector(ExitWorld,0.f));
		Screen->Viewport->UpdateMapGeometry(FGeometry::MakeRoot(FVector2D(1600,900), FSlateLayoutTransform(1.5f, FVector2D(900,400))));
		TestTrue(TEXT("Map origin is independent of window position and DPI"), Screen->Viewport->ViewOrigin.Equals(FVector2D(40,117), .01));
		TestTrue(TEXT("Map fills the whole common window"), Screen->Viewport->ViewSize.Equals(FVector2D(1520,693), .01));
	}
	// Optional editor-only render fixture from the reviewed capture. Never loads a profile or starts a raid.
	FString CaptureReference;
	if (CityMap && FParse::Value(FCommandLine::Get(),TEXT("PDMapCaptureReference="),CaptureReference))
	{
		FString Json;TSharedPtr<FJsonObject> Reference;
		if (!TestTrue(TEXT("Capture fixture is readable"),FFileHelper::LoadFileToString(Json,*CaptureReference)&&FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Reference)&&Reference.IsValid())) { PDTestWorldUtils::DestroyTestWorld(World);return false; }
		const auto Location=[](const TSharedPtr<FJsonValue>& Value)
		{
			const auto& Coordinates=Value->AsObject()->GetArrayField(TEXT("world"));
			return FVector(Coordinates[0]->AsNumber(),Coordinates[1]->AsNumber(),Coordinates[2]->AsNumber());
		};
		Screen->Viewport->ExtractionPoints.Reset();
		for (const auto& Point : Reference->GetArrayField(TEXT("extraction_points")))
		{
			auto* Placed=World->SpawnActor<APDRaidExtractionPoint>();
			Placed->ExitId=FName(*Point->AsObject()->GetStringField(TEXT("exit_id")));
			const FVector Position=Location(Point);Placed->SetActorLocation(Position);
			TestTrue(TEXT("Latest placed extraction point is inside the recaptured map"),CityMap->ContainsWorld(FVector2D(Position)));
			Screen->Viewport->ExtractionPoints.Add(Placed);
		}
		const auto& Starts=Reference->GetArrayField(TEXT("player_starts"));
		if (TestTrue(TEXT("Latest map has a player start"),!Starts.IsEmpty()))
		{
			const FVector Start=Location(Starts[0]);Controller->SetInitialLocationAndRotation(Start,FRotator::ZeroRotator);
			TestTrue(TEXT("Latest player start is inside the recaptured map"),CityMap->ContainsWorld(FVector2D(Start)));
			TestTrue(TEXT("Map viewer uses the latest start location"),Controller->GetFocalLocation().Equals(Start,.01));
			FVector2D StartPixel;
			TestTrue(TEXT("The latest player start appears in the lower right"),CityMap->WorldToImage(FVector2D(Start),StartPixel)&&StartPixel.X>CityMap->ImageSize.X*.5&&StartPixel.Y>CityMap->ImageSize.Y*.5);
		}
	}
	const auto Capture = [&](const TCHAR* Filename,const FVector2D Size)
	{
		if (!FApp::CanEverRender()) return;
		Screen->UpdateOutsideBlur(FGeometry::MakeRoot(Size,FSlateLayoutTransform()));
		const FString Directory = FPaths::ProjectSavedDir() / TEXT("RaidMapQuest/20261112/Screens");
		IFileManager::Get().MakeDirectory(*Directory, true);
#if WITH_EDITOR
		FAssetCompilingManager::Get().FinishAllCompilation();
#endif
		if (CityMap) if (auto* Texture=CityMap->Image.LoadSynchronous()) { Texture->SetForceMipLevelsToBeResident(30.f);Texture->WaitForStreaming(); }
		TFunction<void(UUserWidget*)> InvalidateTree;
		InvalidateTree=[&](UUserWidget* Owner)
		{
			Owner->WidgetTree->ForEachWidget([&](UWidget* Widget)
			{
				Widget->InvalidateLayoutAndVolatility();
				if (auto Cached=Widget->GetCachedWidget()) Cached->Invalidate(EInvalidateWidgetReason::Paint);
				if (auto* Child=Cast<UUserWidget>(Widget)) if (Child->WidgetTree) InvalidateTree(Child);
			});
		};
		InvalidateTree(Screen); FWidgetRenderer Renderer(true);
		auto* Target=FWidgetRenderer::CreateTargetFor(Size,TF_Bilinear,false);
		if (!TestNotNull(TEXT("Native map render target"),Target)) return;
		Renderer.DrawWidget(Target,Slate,Size,0.f);FlushRenderingCommands();InvalidateTree(Screen);Renderer.DrawWidget(Target,Slate,Size,0.f);
		TArray<FColor> Pixels;FReadSurfaceDataFlags Flags(RCM_UNorm);Flags.SetLinearToGamma(false);
		if (!TestTrue(TEXT("Native map pixels readable"),Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels,Flags))) return;
		TArray64<uint8> Bytes;const FImageView Image(Pixels.GetData(),FMath::RoundToInt(Size.X),FMath::RoundToInt(Size.Y),EGammaSpace::sRGB);
		TestTrue(TEXT("Native map screenshot saved"),FImageUtils::CompressImage(Bytes,TEXT("png"),Image) && FFileHelper::SaveArrayToFile(Bytes,*(Directory/FString::Printf(TEXT("%s-%d.png"),Filename,FMath::RoundToInt(Size.X)))));
		const auto Root=FGeometry::MakeRoot(Size,FSlateLayoutTransform());
		FBox2D Window,Left,Legend;
		TestTrue(TEXT("Common map window resolves"),Screen->ResolveCanvasArea(Screen->GetWidgetFromName(TEXT("MapWindow")),Root,Window));
		TestTrue(TEXT("Quest overlay resolves"),Screen->ResolveCanvasArea(Screen->QuestPanel,Root,Left));
		TestTrue(TEXT("Legend overlay resolves"),Screen->ResolveCanvasArea(Screen->GetWidgetFromName(TEXT("LegendPanel")),Root,Legend));
		TestTrue(TEXT("Quest and compact legend live inside the map window"),Window.IsInsideOrOn(Left.Min)&&Window.IsInsideOrOn(Left.Max)&&Window.IsInsideOrOn(Legend.Min)&&Window.IsInsideOrOn(Legend.Max)&&Legend.GetSize().Y<Window.GetSize().Y*.7f);
		if (CityMap && Screen->GetMap())
		{
			const FVector2D ImageMin=Screen->ImageToLocal(FVector2D::ZeroVector),ImageMax=Screen->ImageToLocal(FVector2D(CityMap->ImageSize));
			TestTrue(TEXT("The map image covers the entire window behind both panels"),ImageMin.X<=Window.Min.X+.01&&ImageMin.Y<=Window.Min.Y+.01&&ImageMax.X>=Window.Max.X-.01&&ImageMax.Y>=Window.Max.Y-.01);
			TestTrue(TEXT("Overlay backgrounds let the map continue behind them"),CastChecked<UBorder>(Screen->QuestPanel)->GetBrushColor().A<1.f&&CastChecked<UBorder>(Screen->GetWidgetFromName(TEXT("LegendPanel")))->GetBrushColor().A<1.f);
		}
		Screen->UpdateOutsideBlur(Root);
		for (const TCHAR* Name : {TEXT("Blur_Top"),TEXT("Blur_Bottom"),TEXT("Blur_Left"),TEXT("Blur_Right")})
		{
			auto* Blur=Cast<UBackgroundBlur>(Screen->GetWidgetFromName(Name));
			if (!TestNotNull(TEXT("Four outside-only blur regions"),Blur)) continue;
			auto* Layout=CastChecked<UCanvasPanelSlot>(Blur->Slot);
			const FBox2D Area(Layout->GetPosition(),Layout->GetPosition()+Layout->GetSize());
			TestTrue(TEXT("Blur never covers the interior map window"),Area.Max.X<=Window.Min.X+.01 || Area.Min.X>=Window.Max.X-.01 || Area.Max.Y<=Window.Min.Y+.01 || Area.Min.Y>=Window.Max.Y-.01);
		}
	};
	TestTrue(TEXT("Map updates preserve artist-edited marker dimensions"), Screen->ExtractionMarkerBrush.ImageSize.Equals(FVector2D(38,38)));
	Screen->ExtractionMarkerBrush.ImageSize = AuthoredMarkerSize;
	const float BeforeZoom=Screen->GetZoom();
	Screen->NativeOnMouseWheel(Geometry,FPointerEvent(0,FVector2D(800,450),FVector2D(800,450),{},EKeys::Invalid,2.f,FModifierKeysState()));
	TestTrue(TEXT("Central map zoom remains active beside quests"),Screen->GetZoom()>BeforeZoom);
	const FVector2D BeforeCenter=Screen->Viewport->ViewCenter;
	Screen->QuestPage->ToggleExpansion(TEXT("Active"));
	TestTrue(TEXT("Collapsing a quest preserves map position and zoom"),Screen->Viewport->ViewCenter.Equals(BeforeCenter) && Screen->GetZoom()>BeforeZoom);
	TestFalse(TEXT("Active quest collapsed"),Screen->QuestPage->ExpandedQuests.Contains(TEXT("Active")));
	Screen->QuestPage->ToggleExpansion(TEXT("Active"));
	Bag->Container.TryAddAll(FPDItemInstance::MakeNew(Gunpowder,3),*Catalog);++Bag->Revision;Inventory->OnInventoryChanged.Broadcast();
	TestEqual(TEXT("Inventory notification updates bag quantity"),Screen->QuestPage->QuestEntries[0].Details[0].BagCount,3);
	TestTrue(TEXT("Inventory notification preserves expanded cards"),Screen->QuestPage->ExpandedQuests.Contains(TEXT("Active")));
	Bag->Container.TryConsumeByItemId(Gunpowder,2);++Bag->Revision;Inventory->OnInventoryChanged.Broadcast();
	TestEqual(TEXT("Dropping or using materials reduces displayed progress"),Screen->QuestPage->QuestEntries[0].Details[0].BagCount,1);
	Capture(TEXT("QuestZoomed"),{1920,1080});Screen->ZoomAt({800,450},-100.f);
	for (const FVector2D Size : {FVector2D(1920,1080),FVector2D(1280,720)}) Capture(TEXT("QuestExpanded"),Size);
	Screen->QuestPage->ToggleExpansion(TEXT("Active"));Capture(TEXT("QuestCollapsed"),{1920,1080});Screen->QuestPage->ToggleExpansion(TEXT("Active"));
	// Stress scrolling with actual existing title/material strings, never saved to the project table.
	for (int32 Index=0;Index<9;++Index)
	{
		const FName Id(*FString::Printf(TEXT("Fixture%02d"),Index));Table->AddRow(Id,Index%2 ? Row : MultiRow);Runtime->AcceptedQuests.Add(Id);
	}
	++Runtime->Revision;Service->OnRuntimeChanged.Broadcast();
	for (const auto& Entry : Screen->QuestPage->QuestEntries) Screen->QuestPage->ExpandedQuests.Add(Entry.Id);
	Screen->QuestPage->ApplyExpansion();
	Capture(TEXT("QuestLongList"),{1920,1080});Capture(TEXT("QuestLongList"),{1280,720});
	Screen->QuestScrollBox->SetScrollOffset(90.f);
	++Bag->Revision;Inventory->OnInventoryChanged.Broadcast();
	TestEqual(TEXT("Inventory updates preserve quest scroll offset"),Screen->QuestScrollBox->GetScrollOffset(),90.f);
	Screen->QuestScrollBox->SetScrollOffset(0.f);
	Runtime->AcceptedQuests.Reset();
	++Runtime->Revision;
	Screen->NativeTick(Geometry, 1.f / 60.f);
	TestEqual(TEXT("Tick does not poll quest revisions"), Screen->QuestPage->QuestEntries.Num(), 10);
	Service->OnRuntimeChanged.Broadcast();
	TestTrue(TEXT("The service notification removes finished quests from the open tab"), Screen->QuestPage->QuestEntries.IsEmpty());
	Capture(TEXT("QuestEmpty"),{1920,1080});Capture(TEXT("QuestEmpty"),{1280,720});
	TestTrue(TEXT("The visible quest panel retains its notification subscription"), Service->OnRuntimeChanged.IsBoundToObject(Screen->QuestPage.Get()));
	Screen->QuestPage->Close();
	TestFalse(TEXT("Closing releases quest notifications"),Service->OnRuntimeChanged.IsBoundToObject(Screen->QuestPage.Get()));
	TestFalse(TEXT("Closing releases bag notifications"),Inventory->OnInventoryChanged.IsBound());
	*Runtime = State;
	Screen->QuestPage->Open();
	TestEqual(TEXT("Reopening reads the latest state"), Screen->QuestPage->QuestEntries.Num(), 1);
	Screen->QuestPage->ToggleExpansion(TEXT("Active"));
	Bag->Container=FPDItemContainer(8,0.f);++Bag->Revision;Inventory->OnInventoryChanged.Broadcast();
	auto* ZeroCount=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Screen->QuestList,TEXT("ObjectiveCount")));
	TestTrue(TEXT("Known zero progress uses numbers only"),ZeroCount && ZeroCount->GetText().ToString()==TEXT("0 / 5"));
	Capture(TEXT("QuestKnownZero"),{1920,1080});
	Bag->Container=FPDItemContainer();++Bag->Revision;Inventory->OnInventoryChanged.Broadcast();
	TestFalse(TEXT("Unready bag does not display false zero progress"),Screen->QuestPage->QuestEntries[0].Details[0].bHasBagCount);
	auto* UnknownCount=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Screen->QuestList,TEXT("ObjectiveCount")));
	TestTrue(TEXT("Unknown progress uses a dash rather than a fake zero"),UnknownCount && UnknownCount->GetText().ToString()==TEXT("- / 5"));
	Capture(TEXT("QuestUnknownCount"),{1920,1080});
	Screen->Viewport->SetMap(nullptr);Capture(TEXT("NoMap"),{1920,1080});
	Screen->QuestPage->Close();
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
#endif
