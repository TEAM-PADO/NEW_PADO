#if WITH_DEV_AUTOMATION_TESTS
#include "UI/NPC/Widget/PDNPCDesigner.h"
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
#include "Components/WidgetSwitcher.h"
#include "Components/UniformGridPanel.h"
#include "Core/Station/PDStationGameState.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "NPC/PDServiceNPC.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCMenuBookmark.h"
#include "UI/NPC/Widget/PDTradeItemButton.h"
#include "UI/NPC/Widget/PDTradeInventoryPanel.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryCellWidget.h"
#include "UObject/UObjectIterator.h"
#include "CommonTextBlock.h"
#include "Components/SizeBox.h"
#include "UI/NPC/PDTradeViewModel.h"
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
	// The streamed package world is a temporary capture fixture. LoadLevelInstance
	// can leave RF_Standalone on it; that flag survives GC and crashes the next
	// editor map change even after the preview's owning world is destroyed.
	if (ULevel* PreviewLevel = StationLevel->GetLoadedLevel())
	{
		if (UWorld* PackageWorld = Cast<UWorld>(PreviewLevel->GetOuter()))
		{
			PackageWorld->ClearFlags(RF_Standalone);
		}
	}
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
	TFunction<void()> BeforeCaptureFrame;
	const auto Capture = [&](const TCHAR* Mode, FIntPoint Size)
	{
		Scene->SetInitialSize(Size);
		Controller->PlayerCameraManager->UpdateCamera(1.f);
		FWidgetRenderer Renderer(false);
		UTextureRenderTarget2D* Image = nullptr;
		for (int32 Frame=0; Frame<4; ++Frame)
		{
			if (BeforeCaptureFrame) BeforeCaptureFrame();
			++GFrameCounter;
			World->SendAllEndOfFrameUpdates();
			Scene->Draw();
			Image = Renderer.DrawWidget(Composite,FVector2D(Size));
		}
		FBufferArchive Bytes;
		const FString File=FString::Printf(TEXT("%s-%dx%d.png"),Mode,Size.X,Size.Y);
		TestTrue(TEXT("Combined game scene and UI capture saves"),Image && FImageUtils::ExportRenderTarget2DAsPNG(Image,Bytes) && FFileHelper::SaveArrayToFile(Bytes,*(Directory/File)));
		const UWidget* Panel=PDNPCDesigner::FindWidget(Screen, TEXT("Border_Window"));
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
			const auto* Host=Cast<UVerticalBox>(PDNPCDesigner::FindWidget(Screen, TEXT("PendingPage")));
			const auto* View=Host && Host->GetChildrenCount() ? Cast<UUserWidget>(Host->GetChildAt(0)) : nullptr;
			const UWidget* Action=View ? View->GetWidgetFromName(TEXT("CraftConfirmButton")) : nullptr;
			const UWidget* Clip=PDNPCDesigner::FindWidget(Screen, TEXT("RecipeScroll"));
			if (TestNotNull(TEXT("Craft action exists"),Action) && TestNotNull(TEXT("Craft content viewport exists"),Clip))
			{
				const FVector2D Bottom=Action->GetCachedGeometry().LocalToAbsolute(Action->GetCachedGeometry().GetLocalSize());
				const FVector2D ClipBottom=Clip->GetCachedGeometry().LocalToAbsolute(Clip->GetCachedGeometry().GetLocalSize());
				TestTrue(TEXT("Craft action is fully visible without scrolling the page"),Bottom.Y<=ClipBottom.Y+1.f);
			}
		}
		if (FString(Mode).StartsWith(TEXT("Trade")))
		{
			const auto* InventoryHost = Cast<USizeBox>(PDNPCDesigner::FindWidget(Screen, TEXT("InventoryHost")));
			const auto* InventoryPanel = InventoryHost ? Cast<UPDTradeInventoryPanel>(InventoryHost->GetContent()) : nullptr;
			if (TestNotNull(TEXT("Production trade uses the inventory and stash panel"), InventoryPanel))
			{
				const UWidget* Bag = InventoryPanel->GetInventoryArea();
				const UWidget* Stash = InventoryPanel->GetStashArea();
				if (TestNotNull(TEXT("Carried inventory is visible"), Bag) && TestNotNull(TEXT("Stash is visible"), Stash))
				{
					TestTrue(TEXT("Stash is below carried inventory"), Stash->GetCachedGeometry().GetAbsolutePosition().Y >= Bag->GetCachedGeometry().LocalToAbsolute(Bag->GetCachedGeometry().GetLocalSize()).Y - 1.f);
					TestTrue(TEXT("Stash has visible space"), Stash->GetCachedGeometry().GetLocalSize().Y > 40.f);
				}
				const auto* Offers = Cast<UUniformGridPanel>(PDNPCDesigner::FindWidget(Screen, TEXT("OfferGrid")));
				if (Screen->GetActiveShopTab() == EPDShopTab::Other)
					TestTrue(TEXT("Attaching owned inventory preserves actual shop offers"), Offers && Offers->GetChildrenCount() > 0);
				const auto* Offer = Offers && Offers->GetChildrenCount() ? Cast<UPDTradeItemButton>(Offers->GetChildAt(0)) : nullptr;
				const auto* Visual = Offer ? Cast<UPDInventoryItemWidget>(Offer->GetWidgetFromName(TEXT("ItemVisual"))) : nullptr;
				if (Offer && TestNotNull(TEXT("Shop uses the shared inventory item tile"), Visual))
				{
					const FVector2D ShopSize = Visual->GetCachedGeometry().GetAbsoluteSize();
					TestTrue(TEXT("Shop item frame is square"), FMath::IsNearlyEqual(ShopSize.X,ShopSize.Y,1.f));
					int32 Cells = 0;
					for (TObjectIterator<UPDInventoryCellWidget> It; It; ++It)
						if (It->IsIn(InventoryPanel) && It->GetCachedGeometry().GetLocalSize().X > 0)
						{
							++Cells;
							TestTrue(TEXT("Inventory and stash squares match the shop square"), It->GetCachedGeometry().GetAbsoluteSize().Equals(ShopSize,1.f));
						}
					TestTrue(TEXT("Both storage grids contain real cells"), Cells > 16);
				}
			}
			const UWidget* OldHint = PDNPCDesigner::FindWidget(Screen, TEXT("InventoryHint"));
			TestTrue(TEXT("Obsolete sale tab instruction is hidden or removed"), !OldHint || OldHint->GetVisibility() == ESlateVisibility::Collapsed);
			for (const TCHAR* Name : {TEXT("TradeQuantityRow"), TEXT("ConfirmButton"), TEXT("ResetButton"), TEXT("ShopTabs")})
			{
				const auto* Sources=Cast<UWidgetSwitcher>(PDNPCDesigner::FindWidget(Screen, TEXT("TradeSources")));
				if (FCString::Strcmp(Name,TEXT("ShopTabs"))==0 && Sources && Sources->GetActiveWidgetIndex()!=0) continue;
				if (FCString::Strcmp(Name,TEXT("ShopTabs"))!=0 && Screen->ViewModel && Screen->ViewModel->Mode==EPDTradeMode::Buy) continue;
				const UWidget* Control=PDNPCDesigner::FindWidget(Screen, Name);
				if (!Control || !Control->IsVisible()) continue;
				const FGeometry& Geometry=Control->GetCachedGeometry();
				const FVector2D Top=RootGeometry.AbsoluteToLocal(Geometry.GetAbsolutePosition());
				const FVector2D Bottom=RootGeometry.AbsoluteToLocal(Geometry.LocalToAbsolute(Geometry.GetLocalSize()));
				TestTrue(FString::Printf(TEXT("Trade control %s remains inside the panel"),Name),
					Top.X>=PanelStart.X-1.f && Top.Y>=PanelStart.Y-1.f && Bottom.X<=PanelStart.X+PanelSize.X+1.f && Bottom.Y<=PanelStart.Y+PanelSize.Y+1.f);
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
	FPDNPCMenuBookmark CoreRecipe;
	CoreRecipe.ServiceTab = EPDServiceTab::Craft;
	CoreRecipe.OfferId = TEXT("Item.Id.Core.Lesser");
	Screen->RestoreMenuBookmark(CoreRecipe);
	TestEqual(TEXT("Blacksmith exposes core production through craft"), Screen->CaptureMenuBookmark().OfferId, CoreRecipe.OfferId);
	Capture(TEXT("CoreCraft"),FIntPoint(1920,1080));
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
		TestFalse(TEXT("Doctor no longer offers core crafting"), PDServiceNPCUI::GetTabs(*NPC).Contains(EPDServiceTab::CoreCraft));
		Screen->ShowServiceTab(EPDServiceTab::Upgrade);
		Capture(TEXT("Research"),FIntPoint(1920,1080));
		Capture(TEXT("Research"),FIntPoint(1280,720));
	}
	APDServiceNPC* Supplier = nullptr;
	for (TActorIterator<APDServiceNPC> It(World); It; ++It)
		if (It->GetServiceRole() == EPDServiceNPCRole::Supplier) { Supplier = *It; break; }
	if (TestNotNull(TEXT("Actual supplier from the station level"),Supplier))
	{
		Screen->DeactivateWidget();
		NPC = Supplier;
		if (auto* Inventory = UPDInventoryComponent::FindForPawn(Pawn))
		{
			TestTrue(TEXT("Temporary inventory provides real items for the sale preview"),
				Inventory->ServerCreateItem(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal")),3) == EPDItemContainerResult::Success);
			TestTrue(TEXT("Temporary stash provides a real sale source"),
				Inventory->ServerCreateInStash(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal")),2) == EPDItemContainerResult::Success);
		}
		Pawn->SetActorLocation(NPC->GetActorLocation()+NPC->GetActorForwardVector()*100.f);
		TestTrue(TEXT("Supplier uses the real service binding"),Controller->GetInventoryCommandComponent()->ServerOpenService(NPC));
		Screen->ActivateWidget();
		PDServiceNPCUI::ConfigureScreen(*Screen,*NPC);
		Controller->PlayerCameraManager->UpdateCamera(1.f);
		Screen->ShowTradeTab();
		Capture(TEXT("Trade"),FIntPoint(1920,1080));
		Capture(TEXT("Trade"),FIntPoint(1280,720));
		Capture(TEXT("Trade"),FIntPoint(1024,768));
		if (auto* Offers = Cast<UUniformGridPanel>(PDNPCDesigner::FindWidget(Screen, TEXT("OfferGrid"))); Offers && Offers->GetChildrenCount())
		{
			auto* Tile = Cast<UPDTradeItemButton>(Offers->GetChildAt(0));
			if (TestNotNull(TEXT("Supplier offer supports contextual preview"), Tile))
			{
				BeforeCaptureFrame = [Tile] { Tile->OnHovered().Broadcast(); };
				Capture(TEXT("Trade-Hover"),FIntPoint(1920,1080));
				BeforeCaptureFrame = nullptr;
				Tile->OnClicked().Broadcast();
				Capture(TEXT("Trade-Pinned"),FIntPoint(1920,1080));
				Capture(TEXT("Trade-Pinned"),FIntPoint(1280,720));
			}
		}
		if (auto* Toggle = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(Screen, TEXT("TradeInventoryToggle"))))
		{
			Toggle->OnClicked().Broadcast();
			Capture(TEXT("Trade-Bag"),FIntPoint(1920,1080));
			Toggle->OnClicked().Broadcast();
		}
		if (Screen->HasShopTabs())
		{
			auto* Ammo = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(Screen, TEXT("ShopFilter_Ammo")));
			if (TestNotNull(TEXT("Shop category uses the compact authored button"),Ammo))
			{
				TestTrue(TEXT("Shop category click is bound"),Ammo->OnClicked().IsBound());
				Ammo->OnClicked().Broadcast();
				TestTrue(TEXT("Shop category click changes selection"),Screen->GetActiveShopTab()==EPDShopTab::Ammo);
			}
		}
		if (auto* InventoryHost = Cast<USizeBox>(PDNPCDesigner::FindWidget(Screen, TEXT("InventoryHost"))))
			if (auto* InventoryPanel = Cast<UPDTradeInventoryPanel>(InventoryHost->GetContent()))
				if (const UPDInventoryComponent* Inventory = InventoryPanel->GetInventory(); Inventory && !Inventory->GetStash().GetEntries().IsEmpty())
				{
					const auto& Entry = Inventory->GetStash().GetEntries()[0];
					const FName StackId = UPDTradeInventoryPanel::MakeStackId(Entry.Item,Entry.SlotIndex,true);
					InventoryPanel->OnStackChosen.Broadcast(StackId,1);
					TestTrue(TEXT("Stash selection enters sale mode directly"), Screen->ViewModel->Mode == EPDTradeMode::Sell);
					TestTrue(TEXT("Stash selection retains the real owned stack"), Screen->ViewModel->SellLines.Num() == 1 && Screen->ViewModel->SellLines[0].EntryId == StackId);
					Screen->ShowShopTab(EPDShopTab::Other);
					Capture(TEXT("Trade-StashSale"),FIntPoint(1920,1080));
				}
		if (TestNotNull(TEXT("Supplier has a trade view model"),Screen->ViewModel.Get()))
		{
			Screen->ViewModel->SetMode(EPDTradeMode::Sell);
			Screen->ShowTradeTab();
			if (!Screen->ViewModel->Snapshot.SellableStacks.IsEmpty())
			{
				const auto& Stack=Screen->ViewModel->Snapshot.SellableStacks[0];
				TestTrue(TEXT("Sellable item does not show a stale development status as its description"),Stack.Description.IsEmpty());
				Screen->RegisterSale(Stack.EntryId,1);
			}
			Capture(TEXT("Trade-Sell"),FIntPoint(1920,1080));
			Capture(TEXT("Trade-Sell"),FIntPoint(1280,720));
		}
	}
	FFileHelper::SaveStringArrayToFile(Metrics,*(Directory/TEXT("CompositionMetrics.txt")));
	return true;
}
#endif
