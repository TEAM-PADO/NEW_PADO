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
#include "UI/Map/PDMapStyle.h"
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
	FPDServiceQuestData EventQuest;EventQuest.TitleKey=Row.TitleKey;
	FPDServiceRuntimeState EventState;EventState.AcceptedQuests={TEXT("Events")};
	for(const auto Type:{EPDQuestObjectiveType::Visit,EPDQuestObjectiveType::Kill,EPDQuestObjectiveType::Extract})
	{
		FPDQuestObjective Goal;Goal.Id=FName(*FString::Printf(TEXT("Goal%d"),int32(Type)));Goal.Type=Type;Goal.Count=3;
		Goal.Description=FText::FromName(Goal.Id);Goal.Targets={FName(*FString::Printf(TEXT("Target%d"),int32(Type)))};EventQuest.Objectives.Add(Goal);
		FPDQuestObjectiveProgress Progress;Progress.QuestId=TEXT("Events");Progress.ObjectiveId=Goal.Id;Progress.Count=2;EventState.QuestObjectives.Add(Progress);
	}
	Table->AddRow(TEXT("Events"),EventQuest);
	const auto Events=UPDMapQuestPage::BuildQuestEntries(EventState,Table);
	if(TestEqual(TEXT("Raid lists visit, kill and extraction goals"),Events[0].Details.Num(),3))
		for(const auto& Goal:Events[0].Details)TestTrue(TEXT("Event progress comes from shared saved counters"),Goal.bHasBagCount && Goal.BagCount==2 && Goal.Required==3);
	TestEqual(TEXT("Every unfinished goal offers its targets to the map zones"),Events[0].ActiveTargets.Num(),3);
	{
		FPDServiceQuestData Mixed;Mixed.TitleKey=Row.TitleKey;
		FPDServiceRuntimeState MixedState;MixedState.AcceptedQuests={TEXT("Mixed")};
		for (const TCHAR* Name : {TEXT("Done"),TEXT("Open")})
		{
			FPDQuestObjective Goal;Goal.Id=Name;Goal.Type=EPDQuestObjectiveType::Kill;Goal.Count=1;Goal.Targets={FName(Name)};
			Goal.Description=FText::FromString(Name);Mixed.Objectives.Add(Goal);
			FPDQuestObjectiveProgress Progress;Progress.QuestId=TEXT("Mixed");Progress.ObjectiveId=Goal.Id;
			Progress.Count=FCString::Strcmp(Name,TEXT("Done"))==0 ? 1 : 0;MixedState.QuestObjectives.Add(Progress);
		}
		Table->AddRow(TEXT("Mixed"),Mixed);
		const auto MixedEntries=UPDMapQuestPage::BuildQuestEntries(MixedState,Table);
		TestTrue(TEXT("Only goals still in progress circle their zones"),MixedEntries.Num()==1 &&
			MixedEntries[0].ActiveTargets==TArray<FName>{TEXT("Open")});
	}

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
	Bag->Container=FPDItemContainer(8,0.f); Bag->Stash=FPDItemContainer(8,0.f); Bag->SafePocket=FPDItemContainer(8,0.f);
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
	TestTrue(TEXT("Raid quest progress includes twenty secured in the stash"),Zero[0].Details[0].bHasBagCount && Zero[0].Details[0].BagCount==20);
	Bag->Container.TryAddAll(FPDItemInstance::MakeNew(Gunpowder,3),*Catalog);
	Bag->SafePocket.TryAddAll(FPDItemInstance::MakeNew(Gunpowder,2),*Catalog);
	const auto Combined=UPDMapQuestPage::BuildQuestEntries(State,Table,Inventory);
	TestEqual(TEXT("One progress value includes bag, stash and safe pocket"),Combined[0].Details[0].BagCount,25);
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
	Screen->ForceLayoutPrepass();
	TestTrue(TEXT("Quest and legend panels initially leave the map unobstructed"),
		Screen->QuestPanel->GetVisibility()==ESlateVisibility::Collapsed && Screen->LegendPanel->GetVisibility()==ESlateVisibility::Collapsed);
	if (!TestNotNull(TEXT("Quest panel toggle"),Screen->Button_ToggleQuests.Get()) ||
		!TestNotNull(TEXT("Legend panel toggle"),Screen->Button_ToggleLegend.Get()))
	{ PDTestWorldUtils::DestroyTestWorld(World);return false; }
	Screen->Button_ToggleQuests->OnClicked.Broadcast();
	Screen->Button_ToggleLegend->OnClicked.Broadcast();
	// Simulate the layout pass between opening a panel and the next input event.
	Screen->ForceLayoutPrepass();
	const auto Shared=Service->EvaluateQuest(TEXT("Active"));
	TestEqual(TEXT("Actual raid page uses the shared block reason"),Screen->QuestPage->QuestEntries[0].Evaluation.Reason,Shared.Reason);
	TestEqual(TEXT("Actual raid page uses the shared submission decision"),Screen->QuestPage->QuestEntries[0].Evaluation.bCanSubmit,Shared.bCanSubmit);
	TestTrue(TEXT("Map discovers the existing placed extraction point"), Screen->Viewport->ExtractionPoints.Contains(Exit));
	if (!TestNotNull(TEXT("Map WBP selects its shared visual data"),Screen->GetMapStyle())) {PDTestWorldUtils::DestroyTestWorld(World);return false;}
	Screen->MapStyle=DuplicateObject<UPDMapStyle>(Screen->MapStyle.Get(),Screen);
	TestNotNull(TEXT("Extraction artwork comes from the shared map style"), Screen->MapStyle->Extraction.Brush.GetResourceObject());
	TestNotNull(TEXT("Player artwork comes from the shared map style"), Screen->MapStyle->Player.Brush.GetResourceObject());
	const FVector2D AuthoredMarkerSize = Screen->MapStyle->Extraction.Brush.ImageSize;
	Screen->MapStyle->Extraction.Brush.ImageSize = FVector2D(38,38);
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
	TestFalse(TEXT("Legend excludes map clicks"),Screen->Viewport->IsInsideMapArea({1450,250}));
	Click({1450,250});TestFalse(TEXT("Legend cannot start map dragging"),Screen->Viewport->bDragging);
	Click({1450,730});TestTrue(TEXT("Space below the compact legend belongs to the map"),Screen->Viewport->bDragging);Screen->Viewport->CancelDrag();
	const UPDMapData* CityMap = LoadObject<UPDMapData>(nullptr, TEXT("/Game/PADO/UI/Map/DA_Map_RuinedCity.DA_Map_RuinedCity"));
	if (TestNotNull(TEXT("Ruined city map data"), CityMap))
	{
		TestTrue(TEXT("City map has valid coordinate calibration"), CityMap->IsValidMap());
		TestFalse(TEXT("City map retains its original unmirrored texture orientation"),CityMap->bFlipVertically);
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
			TestTrue(TEXT("The latest player start stays inside the original map orientation"),CityMap->WorldToImage(FVector2D(Start),StartPixel)&&CityMap->ContainsWorld(FVector2D(Start)));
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
			FBox2D ImageBounds(ForceInit);
			for (const FVector2D Corner : {FVector2D::ZeroVector,FVector2D(CityMap->ImageSize.X,0),FVector2D(0,CityMap->ImageSize.Y),FVector2D(CityMap->ImageSize)})
				ImageBounds+=Screen->ImageToLocal(Corner);
			const FVector2D ImageMin=ImageBounds.Min,ImageMax=ImageBounds.Max;
			Window=FBox2D(Window.Min.ComponentMax(ImageMin),Window.Max.ComponentMin(ImageMax));
			TestTrue(TEXT("Overlay backgrounds let the map continue behind them"),CastChecked<UBorder>(Screen->QuestPanel)->GetBrushColor().A<1.f&&CastChecked<UBorder>(Screen->GetWidgetFromName(TEXT("LegendPanel")))->GetBrushColor().A<1.f);
		}
		Screen->UpdateOutsideBlur(Root);
		for (const TCHAR* Name : {TEXT("Blur_Top"),TEXT("Blur_Bottom"),TEXT("Blur_Left"),TEXT("Blur_Right")})
		{
			auto* Blur=Cast<UBackgroundBlur>(Screen->GetWidgetFromName(Name));
			if (!TestNotNull(TEXT("Four outside-only blur regions"),Blur)) continue;
			auto* Layout=CastChecked<UCanvasPanelSlot>(Blur->Slot);
			const FBox2D Area(Layout->GetPosition(),Layout->GetPosition()+Layout->GetSize());
			TestTrue(TEXT("Blur never covers the visible map"),Area.Max.X<=Window.Min.X+.01 || Area.Min.X>=Window.Max.X-.01 || Area.Max.Y<=Window.Min.Y+.01 || Area.Min.Y>=Window.Max.Y-.01);
		}
	};
	TestTrue(TEXT("Map updates preserve artist-edited marker dimensions"), Screen->MapStyle->Extraction.Brush.ImageSize.Equals(FVector2D(38,38)));
	Screen->MapStyle->Extraction.Brush.ImageSize = AuthoredMarkerSize;
	const float BeforeZoom=Screen->GetZoom();
	Screen->NativeOnMouseWheel(Geometry,FPointerEvent(0,FVector2D(800,450),FVector2D(800,450),{},EKeys::Invalid,2.f,FModifierKeysState()));
	TestTrue(TEXT("Central map zoom remains active beside quests"),Screen->GetZoom()>BeforeZoom);
	const FVector2D BeforeCenter=Screen->Viewport->ViewCenter;
	Screen->QuestPage->ToggleExpansion(TEXT("Active"));
	TestTrue(TEXT("Collapsing a quest preserves map position and zoom"),Screen->Viewport->ViewCenter.Equals(BeforeCenter) && Screen->GetZoom()>BeforeZoom);
	TestFalse(TEXT("Active quest collapsed"),Screen->QuestPage->ExpandedQuests.Contains(TEXT("Active")));
	Screen->QuestPage->ToggleExpansion(TEXT("Active"));
	Bag->Container.TryAddAll(FPDItemInstance::MakeNew(Gunpowder,3),*Catalog);++Bag->Revision;Inventory->OnInventoryChanged.Broadcast();
	TestEqual(TEXT("Inventory notification updates combined quest quantity"),Screen->QuestPage->QuestEntries[0].Details[0].BagCount,28);
	TestTrue(TEXT("Inventory notification preserves expanded cards"),Screen->QuestPage->ExpandedQuests.Contains(TEXT("Active")));
	Bag->Container.TryConsumeByItemId(Gunpowder,2);++Bag->Revision;Inventory->OnInventoryChanged.Broadcast();
	TestEqual(TEXT("Dropping materials reduces progress while preserving stash and pocket quantities"),Screen->QuestPage->QuestEntries[0].Details[0].BagCount,26);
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
	Bag->Container=FPDItemContainer(8,0.f);Bag->Stash=FPDItemContainer(8,0.f);Bag->SafePocket=FPDItemContainer(8,0.f);++Bag->Revision;Inventory->OnInventoryChanged.Broadcast();
	auto* ZeroCount=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Screen->QuestList,TEXT("ObjectiveCount")));
	TestTrue(TEXT("Known zero progress uses numbers only"),ZeroCount && ZeroCount->GetText().ToString()==TEXT("0 / 5"));
	Capture(TEXT("QuestKnownZero"),{1920,1080});
	Bag->Container=FPDItemContainer();++Bag->Revision;Inventory->OnInventoryChanged.Broadcast();
	TestFalse(TEXT("Unready bag does not display false zero progress"),Screen->QuestPage->QuestEntries[0].Details[0].bHasBagCount);
	auto* UnknownCount=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Screen->QuestList,TEXT("ObjectiveCount")));
	TestTrue(TEXT("Unknown progress uses a dash rather than a fake zero"),UnknownCount && UnknownCount->GetText().ToString()==TEXT("- / 5"));
	Capture(TEXT("QuestUnknownCount"),{1920,1080});
	// Render all event kinds through the real map rows, alongside the existing material goal.
	Bag->Container=FPDItemContainer(8,0.f);++Bag->Revision;
	auto* ActiveQuest=Table->FindRow<FPDServiceQuestData>(TEXT("Active"),TEXT("Rendered event parity"));
	for(const auto Type:{EPDQuestObjectiveType::Visit,EPDQuestObjectiveType::Kill,EPDQuestObjectiveType::Extract})
	{
		FPDQuestObjective Goal;Goal.Id=FName(*FString::Printf(TEXT("RenderedEvent%d"),int32(Type)));Goal.Type=Type;Goal.Count=3;
		Goal.Description=FText::FromString(Type==EPDQuestObjectiveType::Visit?TEXT("방문 목표"):Type==EPDQuestObjectiveType::Kill?TEXT("처치 목표"):TEXT("탈출 목표"));
		ActiveQuest->Objectives.Add(Goal);
		FPDQuestObjectiveProgress Progress;Progress.QuestId=TEXT("Active");Progress.ObjectiveId=Goal.Id;Progress.Count=2;Runtime->QuestObjectives.Add(Progress);
	}
	++Runtime->Revision;Service->OnRuntimeChanged.Broadcast();
	auto* Rendered=Screen->QuestPage->RenderedRows.FindRef(TEXT("Active")).Get();
	auto* Goals=Rendered?Cast<UVerticalBox>(PDUIAuthored::FindDescendant(*Rendered,TEXT("QuestObjectives"))):nullptr;
	if(TestTrue(TEXT("Actual raid map renders material plus every event goal"),Goals && Goals->GetChildrenCount()==4))
		for(int32 Index=1;Index<4;++Index)
		{
			auto* Label=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Goals->GetChildAt(Index),TEXT("ObjectiveCount")));
			auto* Progress=Cast<UProgressBar>(PDUIAuthored::FindDescendant(*Goals->GetChildAt(Index),TEXT("ObjectiveProgress")));
			TestTrue(TEXT("Actual event count matches shared evaluation"),Label && Label->GetText().ToString()==TEXT("2 / 3"));
			TestTrue(TEXT("Actual event progress bar matches shared evaluation"),Progress && FMath::IsNearlyEqual(Progress->GetPercent(),2.f/3.f));
		}
	Capture(TEXT("QuestSharedEventProgress"),{1920,1080});Capture(TEXT("QuestSharedEventProgress"),{1280,720});
	Screen->Viewport->SetMap(nullptr);Capture(TEXT("NoMap"),{1920,1080});
	Screen->QuestPage->Close();
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
#endif
