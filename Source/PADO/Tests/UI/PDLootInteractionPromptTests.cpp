#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDItemTestUtils.h"
#include "UI/Raid/PDRaidHUDWidget.h"
#include "AI/Boss/BigOne/PDBigOne.h"
#include "UI/Common/PDUIChrome.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Character/PDPlayerController.h"
#include "Character/PDHealthComponent.h"
#include "Core/Raid/PDFieldExitGate.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Settings/PDGameUserSettings.h"
#include "Interaction/Component/PDInteractionComponent.h"
#include "Inventory/Loot/PDCorpseLootComponent.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/PDNPCPromptComponent.h"
#include "Components/Border.h"
#include "Components/BoxComponent.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/WidgetComponent.h"
#include "Camera/CameraActor.h"
#include "Engine/StaticMeshActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "RenderingThread.h"
#include "AssetCompilingManager.h"
#include "EnhancedPlayerInput.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "CommonInputSubsystem.h"
#include "CommonInputSettings.h"
#include "CommonTextBlock.h"
#include "ICommonInputModule.h"
#include "GameFramework/GameMode.h"
#include "Slate/SceneViewport.h"
#include "Slate/SGameLayerManager.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/SViewport.h"
#include "Widgets/SVirtualWindow.h"
#include "Input/HittestGrid.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "HAL/FileManager.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLootInteractionPromptTest, "PADO.UI.Interaction.LootPrompt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDLootInteractionPromptTest::RunTest(const FString&)
{
	if (!FApp::CanEverRender()) { AddInfo(TEXT("Viewport projection requires rendering; run without NullRHI.")); return true; }
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine); Instance->AddToRoot(); Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	auto* Viewport = NewObject<UGameViewportClient>(GEngine); Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	const TSharedRef<SViewport> ViewportWidget = SNew(SViewport);
	TSharedPtr<FSceneViewport> Scene = Viewport->CreateViewport(ViewportWidget); Viewport->Viewport = Scene.Get();
	// SetViewportSize는 실제 SWindow가 있을 때만 동작하므로 숨겨진 검사에는 초기 크기를 지정한다.
	Scene->SetInitialSize(FIntPoint(1280, 720));
	TestEqual(TEXT("Offscreen viewport has a real projection size"), Scene->GetSizeXY(), FIntPoint(1280, 720));
	const TSharedRef<SGameLayerManager> Layers = SNew(SGameLayerManager).SceneViewport(Scene.Get());
	Viewport->SetGameLayerManager(Layers);
	ON_SCOPE_EXIT { World->EndPlay(EEndPlayReason::Quit); Instance->Shutdown(); Viewport->SetGameLayerManager(nullptr); Viewport->Viewport = nullptr; Scene.Reset(); PDTestWorldUtils::DestroyTestWorld(World); Instance->RemoveFromRoot(); };
	FString Error; auto* Player = Instance->CreateLocalPlayer(0, Error, false);
	if (!TestNotNull(TEXT("Local player"), Player)) return false;
	World->InitializeActorsForPlay(FURL());
	auto* Controller = World->SpawnActor<APDPlayerController>();
	Controller->Player = Player; Player->PlayerController = Controller; Controller->SetAsLocalPlayerController();
	Controller->PlayerInput = NewObject<UEnhancedPlayerInput>(Controller);
	Controller->InputComponent = NewObject<UEnhancedInputComponent>(Controller);
	auto* InteractAction = NewObject<UInputAction>(Controller);
	const auto* ControllerAction = FindFProperty<FObjectPropertyBase>(APDPlayerController::StaticClass(), TEXT("InteractAction"));
	auto* Input = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	auto* CommonInput = Player->GetSubsystem<UCommonInputSubsystem>();
	if (!TestNotNull(TEXT("Gameplay interaction action"), InteractAction)
		|| !TestNotNull(TEXT("Player controller's interaction binding"), ControllerAction)
		|| !TestNotNull(TEXT("Local Enhanced Input"), Input)
		|| !TestNotNull(TEXT("Local Common Input"), CommonInput)) return false;
	ControllerAction->SetObjectPropertyValue_InContainer(Controller, InteractAction);
	// Exercise the runtime mapping rebuild without changing the user's saved key profile.
	auto* Mappings = NewObject<UInputMappingContext>(Controller);
	FModifyContextOptions Immediate;
	Immediate.bForceImmediately = true;
	Mappings->MapKey(InteractAction, EKeys::E);
	Input->AddMappingContext(Mappings, 1000, Immediate);
	const ECommonInputType OriginalInputType = CommonInput->GetCurrentInputType();
	const FName DeviceLock(TEXT("PADO.PromptTest"));
	const auto SetDevice = [&](ECommonInputType Device) { CommonInput->AddOrRemoveInputTypeLock(DeviceLock, Device, true); };
	ON_SCOPE_EXIT {
		CommonInput->AddOrRemoveInputTypeLock(DeviceLock, OriginalInputType, false);
		Input->RemoveMappingContext(Mappings, Immediate);
	};
	SetDevice(ECommonInputType::MouseAndKeyboard);
	auto* Pawn = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0, 0, 100));
	Controller->PlayerState = Pawn->GetPlayerState(); Controller->Possess(Pawn);
	auto* Raid = World->SpawnActor<APDRaidGameState>(); World->SetGameState(Raid); Raid->SetMatchState(MatchState::InProgress);
	auto* Camera = World->SpawnActor<ACameraActor>(FVector(-300, 0, 170), FRotator(-5, 0, 0));
	Controller->SetViewTarget(Camera); Controller->PlayerCameraManager->UpdateCamera(0.f);
	auto* UI = Player->GetSubsystem<UPDUISubsystem>(); UI->PlayerControllerChanged(Controller);
	if (!TestNotNull(TEXT("Real gameplay layout"), UI->GetPrimaryLayout())) return false;
	for (const auto Layer : {EPDUILayer::HUD, EPDUILayer::Menu, EPDUILayer::GameMenu, EPDUILayer::Modal})
	{
		UI->GetPrimaryLayout()->GetLayerStack(Layer)->SetTransitionDuration(0.f);
	}
	auto* HUD = Cast<UPDRaidHUDWidget>(UI->GetPrimaryLayout()->GetLayerStack(EPDUILayer::HUD)->GetActiveWidget());
	if (!TestNotNull(TEXT("Common HUD owns the prompt"), HUD)) return false;
	if (!TestNotNull(TEXT("Reuses the shared interaction prompt widget"), HUD->LootPrompt.Get())) return false;
	if (!TestNotNull(TEXT("The raid layout binds a key inside the marker"), HUD->LootPrompt->LootKeyText.Get())) return false;
	if (!TestNotNull(TEXT("The raid layout binds the name and action"),
		HUD->LootPrompt->NameText && HUD->LootPrompt->ActionText ? HUD->LootPrompt->NameText.Get() : nullptr)) return false;
	auto* Square = Cast<UBorder>(HUD->LootPrompt->LootKeyText->GetParent());
	if (!TestNotNull(TEXT("The key is a child of the outline"), Square)) return false;
	TestEqual(TEXT("The marker outline has a transparent interior"), Square->Background.TintColor.GetSpecifiedColor().A, 0.f);
	FWidgetRenderer Renderer(false);
	// 실제 화면처럼 같은 창과 렌더 대상을 유지하면서 갱신한다.
	const TSharedRef<SVirtualWindow> RenderWindow = SNew(SVirtualWindow).Size(FVector2D(1280, 720));
	RenderWindow->SetContent(Layers);
	FHittestGrid HitTestGrid;
	auto* RenderTarget = FWidgetRenderer::CreateTargetFor(FVector2D(1280, 720), TF_Bilinear, false);
	const auto Refresh = [&]()
	{
		++GFrameCounter;
		Renderer.DrawWindow(RenderTarget, HitTestGrid, RenderWindow, 1.f, FVector2D(1280, 720), 1.f/60.f);
		HUD->RefreshWorldPrompts(HUD->GetPaintSpaceGeometry(), 1.f / 30.f);
	};
	const auto Capture = [&](const TCHAR* Name)
	{
		// 에디터를 막 켠 첫 실행에서는 HUD 부품 텍스처가 아직 비동기 컴파일 중이라 슬레이트가 그리지 않는다. 컴파일을 끝낸 뒤 찍는다.
		FAssetCompilingManager::Get().FinishAllCompilation();
		Refresh();
		++GFrameCounter;
		RenderWindow->InvalidateRootLayout();
		RenderWindow->ProcessWindowInvalidation();
		Renderer.DrawWindow(RenderTarget, HitTestGrid, RenderWindow, 1.f, FVector2D(1280, 720), 1.f/60.f);
		FBufferArchive Bytes; const FString Folder = FPaths::ProjectSavedDir() / TEXT("LootPrompt"); IFileManager::Get().MakeDirectory(*Folder, true);
		if (RenderTarget && FImageUtils::ExportRenderTarget2DAsPNG(RenderTarget, Bytes)) FFileHelper::SaveArrayToFile(Bytes, *(Folder / Name));
	};
	auto* Ally = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(400, 0, 100));
	if (!TestNotNull(TEXT("An ally is available for independent marker testing"), Ally)) return false;
	FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(), TEXT("bCanBeDowned"))->SetPropertyValue_InContainer(Ally->GetHealthComponent(), true);
	UPDGE_Damage::ApplyDamage(*Pawn->GetPDAbilitySystemComponent(), *Ally->GetPDAbilitySystemComponent(), 100.f, nullptr);
	auto* Positions = FindFProperty<FArrayProperty>(APDRaidGameState::StaticClass(), TEXT("RaidMapPositions"))
		->ContainerPtrToValuePtr<TArray<FPDRaidMapPosition>>(Raid);
	Positions->Add({Ally->GetPlayerState(), Ally->GetActorLocation(), EPDLifeState::Downed});
	auto* LootWidget = HUD->LootPrompt.Get();
	HUD->LootPrompt = nullptr;
	Refresh();
	TestTrue(TEXT("A downed ally's world marker is projected without a loot widget"), HUD->AllyMarkers.Num() == 1
		&& HUD->AllyMarkers[0].Body.Get() == Ally && HUD->AllyMarkers[0].LifeState == EPDLifeState::Downed);
	HUD->LootPrompt = LootWidget;
	Positions->Reset();
	Ally->Destroy();
	auto* Box = World->SpawnActor<APDLootBoxActor>(FVector(380, 0, 100), FRotator::ZeroRotator);
	auto* BoxMesh = Box->FindComponentByClass<UStaticMeshComponent>();
	BoxMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"))); BoxMesh->SetWorldScale3D(FVector(.5f));
	auto* Interaction = Pawn->GetInteractionComponent();
	const auto Selected = [&]() { AActor* Target = nullptr; UPrimitiveComponent* Aimed = nullptr; Interaction->FindInteractionTarget(Target, Aimed); return Target; };
	const auto IsPreview = [&](AActor* Target)
	{
		return HUD->LootPromptTarget.Get() == Target && HUD->LootPrompt->IsVisible() &&
			!HUD->LootPrompt->IsPromptVisible() && !HUD->LootPrompt->LootKeyText->IsVisible() &&
			HUD->LootPrompt->NameText->GetText().IsEmpty() && HUD->LootPrompt->ActionText->GetText().IsEmpty();
	};
	Refresh();
	TestTrue(TEXT("A visible box in discovery range shows only the square"), IsPreview(Box));
	TestNull(TEXT("Discovering a box does not make it the E target"), Selected());
	auto* PromptSlot = CastChecked<UCanvasPanelSlot>(HUD->LootPrompt->Slot);
	const FVector2D PreviewPosition = PromptSlot->GetPosition();
	const FVector2D PreviewSize = HUD->LootPrompt->GetDesiredSize();
	TestTrue(TEXT("The preview footprint is square"), PreviewSize.X > 0 && FMath::IsNearlyEqual(PreviewSize.X, PreviewSize.Y));
	Box->SetActorLocation(FVector(380, 40, 100));
	const float SearchRemaining = HUD->LootPromptRefreshRemaining;
	HUD->RefreshWorldPrompts(HUD->GetPaintSpaceGeometry(), 1.f / 120.f);
	TestTrue(TEXT("The square follows the tracked box between searches"), IsPreview(Box) && !PromptSlot->GetPosition().Equals(PreviewPosition));
	TestTrue(TEXT("Following the box does not restart the search interval"),
		HUD->LootPromptRefreshRemaining > 0.f && HUD->LootPromptRefreshRemaining < SearchRemaining);
	Box->SetActorLocation(FVector(380, 0, 100));
	int32 Searches = 0;
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		const float Before = HUD->LootPromptRefreshRemaining;
		HUD->RefreshWorldPrompts(HUD->GetPaintSpaceGeometry(), 1.f / 120.f);
		if (HUD->LootPromptRefreshRemaining > Before) ++Searches;
	}
	TestEqual(TEXT("A steady 120 FPS runs 30 target searches in one second"), Searches, 30);
	Capture(TEXT("LootPreview-720p.png"));
	Pawn->SetActorLocation(FVector(170, 0, 100));
	Refresh();
	TestTrue(TEXT("Approaching enables E and details on the discovered box"), Selected() == Box &&
		HUD->LootPrompt->IsPromptVisible() && HUD->LootPrompt->LootKeyText->IsVisible());
	TestTrue(TEXT("The same square stays anchored when details appear"), PromptSlot->GetPosition().Equals(PreviewPosition) &&
		HUD->LootPrompt->GetDesiredSize().Equals(PreviewSize));
	Capture(TEXT("Box-720p.png"));
	Pawn->SetActorLocation(FVector(0, 0, 100));
	Box->SetActorLocation(FVector(150, 0, 100));
	auto* Definition = PDItemTestUtils::MakeHeldItemDefinition(GetTransientPackage(), 0);
	Definition->ItemId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal")); Definition->DisplayName = FText::FromString(TEXT("회복 아이템"));
	Definition->MaxStackSize = 10;
	Definition->Presentation.StaticMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	TestTrue(TEXT("Pickup catalog configured"), PDCharacterTestUtils::GiveItemCatalog(Pawn, {Definition}));
	auto* Item = PDItemTestUtils::SpawnHeldItem(*World, *Definition);
	if (!TestNotNull(TEXT("World item"), Item)) return false;
	Item->SetActorLocation(FVector(160, 120, 100));
	Refresh();
	TestTrue(TEXT("Aimed box has precedence over other nearby loot"), Selected() == Box);
	TestTrue(TEXT("Prompt belongs to the exact E target"), HUD->LootPromptTarget.Get() == Selected());
	TestTrue(TEXT("Selected box shows E inside the square"), HUD->LootPrompt->IsPromptVisible() &&
		HUD->LootPrompt->LootKeyText->IsVisible() && HUD->LootPrompt->LootKeyText->GetText().EqualTo(EKeys::E.GetDisplayName()));
	TestTrue(TEXT("Box card shows only the open action"), HUD->LootPrompt->NameText->GetText().IsEmpty());
	TestEqual(TEXT("Box action is visible on the card"), HUD->LootPrompt->ActionText->GetText().ToString(), FString(TEXT("열기")));
	Mappings->UnmapKey(InteractAction, EKeys::E);
	Mappings->MapKey(InteractAction, EKeys::F);
	Input->RequestRebuildControlMappings(Immediate);
	TestTrue(TEXT("The local player now interacts with F"), Input->QueryKeysMappedToAction(InteractAction).Contains(EKeys::F));
	Refresh();
	TestTrue(TEXT("A visible box updates its key after remapping"), HUD->LootPrompt->LootKeyText->IsVisible()
		&& HUD->LootPrompt->LootKeyText->GetText().EqualTo(EKeys::F.GetDisplayName()));
	SetDevice(ECommonInputType::Gamepad);
	Refresh();
	TestTrue(TEXT("With no gamepad interaction binding the box retains its action but hides its key"),
		HUD->LootPrompt->IsPromptVisible() && !HUD->LootPrompt->LootKeyText->IsVisible());
	const FKey PadKey = EKeys::Gamepad_FaceButton_Left;
	Mappings->MapKey(InteractAction, PadKey);
	Input->RequestRebuildControlMappings(Immediate);
	Refresh();
	TestTrue(TEXT("A new gamepad binding appears on the same box"),
		HUD->LootPrompt->LootKeyText->IsVisible() && HUD->LootPrompt->LootKeyText->GetText().EqualTo(PadKey.GetDisplayName(false)));
	Refresh();
	const FVector2D LongMarkerSize = Square->GetCachedGeometry().GetLocalSize();
	TestTrue(TEXT("The outline fits the full gamepad key label without changing height"),
		LongMarkerSize.X >= HUD->LootPrompt->LootKeyText->GetDesiredSize().X
		&& FMath::IsNearlyEqual(LongMarkerSize.Y, PreviewSize.Y, .1));
	SetDevice(ECommonInputType::MouseAndKeyboard);
	Refresh();
	TestTrue(TEXT("Switching back to keyboard restores F on the box"),
		HUD->LootPrompt->LootKeyText->GetText().EqualTo(EKeys::F.GetDisplayName()));
	TestTrue(TEXT("The single-letter binding restores the original marker footprint"),
		HUD->LootPrompt->GetDesiredSize().Equals(PreviewSize, .1));
	UUserWidget* PromptDesign = CreateWidget<UUserWidget>(Controller, HUD->LootPrompt->LayoutClass);
	const auto* DesignedAction = PromptDesign ? Cast<UCommonTextBlock>(PromptDesign->GetWidgetFromName(TEXT("ActionText"))) : nullptr;
	if (TestNotNull(TEXT("Designed card action"), DesignedAction))
	{
		const FLinearColor AuthoredColor = DesignedAction->GetColorAndOpacity().GetSpecifiedColor();
		const FLinearColor ExpectedColor = FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::SecondaryText,
			AuthoredColor, HUD->LootPrompt.Get()).CopyWithNewOpacity(AuthoredColor.A);
		TestTrue(TEXT("Shared card uses the current palette's secondary text color"),
			HUD->LootPrompt->ActionText->GetColorAndOpacity().GetSpecifiedColor().Equals(ExpectedColor));
	}
	TestTrue(TEXT("Shared card has a real font even when the theme leaves its font empty"), HUD->LootPrompt->ActionText->GetFont().HasValidFont());
	const FVector2D PromptPosition = CastChecked<UCanvasPanelSlot>(HUD->LootPrompt->Slot)->GetPosition();
	TestTrue(TEXT("Card follows the projected object rather than the viewport origin"), PromptPosition.X > 200.f && PromptPosition.Y > 100.f);
	TestTrue(TEXT("Existing E interaction opens that box"), Interaction->TryInteract());
	auto* Commands = Controller->FindComponentByClass<UPDInventoryCommandComponent>();
	TestTrue(TEXT("Server opened the displayed box"), Commands->GetOpenedContainer() == Box->GetLootContainer());
	Commands->CloseContainer();
	auto* Window = UI->PushWidgetToLayer(EPDUILayer::Menu, UPDMapScreenWidget::StaticClass());
	if (!TestNotNull(TEXT("Menu window"), Window)) return false;
	HUD->RefreshWorldPrompts(HUD->GetPaintSpaceGeometry(), 0.f);
	TestFalse(TEXT("Opening a window hides the entire card between searches"), HUD->LootPrompt->IsVisible());
	UI->RemoveWidget(Window);
	Box->SetActorLocation(FVector(5000, 0, 100));
	Item->SetActorLocation(FVector(380, 120, 100));
	Refresh();
	TestTrue(TEXT("A distant ground item shows only the square"), IsPreview(Item));
	Item->SetActorLocation(FVector(160, 120, 100));
	Refresh();
	TestTrue(TEXT("Nearby fallback chooses the item"), Selected() == Item);
	TestTrue(TEXT("Only the newly selected item has a prompt"), HUD->LootPromptTarget.Get() == Item && HUD->LootPrompt->IsPromptVisible());
	TestEqual(TEXT("Item name updates with the E target"), HUD->LootPrompt->NameText->GetText().ToString(), Definition->DisplayName.ToString());
	TestEqual(TEXT("Single item pickup shows its quantity"), HUD->LootPrompt->ActionText->GetText().ToString(), FString(TEXT("줍기 (1개)")));
	// 에디터의 초기 수량 설정을 실제 초기화 API에 전달한다. UI가 같은 액터의 최신 묶음 수량을 읽는다.
	FindFProperty<FIntProperty>(APDWorldItemActor::StaticClass(), TEXT("InitialQuantity"))->SetPropertyValue_InContainer(Item, 5);
	TestTrue(TEXT("Real item initialization applies stack quantity"), Item->InitializeItem(Definition));
	Item->SetActorLocation(FVector(160, 120, 100)); Refresh();
	TestEqual(TEXT("Stack instance really contains five items"), Item->GetItemInstance().Quantity, 5);
	TestEqual(TEXT("Pickup prompt refreshes actual stack quantity"), HUD->LootPrompt->ActionText->GetText().ToString(), FString(TEXT("줍기 (5개)")));
	Capture(TEXT("Item-720p.png"));
	FPDItemInstance CorpseItem = Item->GetItemInstance();
	CorpseItem.InstanceId = FGuid::NewGuid();
	CorpseItem.Quantity = 1;
	// 실제 카메라 가림을 만들어 안내가 벽 뒤로 비치지 않는지 검사한다.
	auto* Wall = World->SpawnActor<AActor>(); auto* WallBody = NewObject<UBoxComponent>(Wall);
	Wall->SetRootComponent(WallBody); WallBody->SetBoxExtent(FVector(10, 1000, 1000)); WallBody->SetCollisionProfileName(TEXT("BlockAll")); WallBody->RegisterComponent(); Wall->SetActorLocation(FVector(80, 0, 100));
	Refresh(); TestFalse(TEXT("Wall hides prompt"), HUD->LootPrompt->IsVisible());
	Item->SetActorLocation(FVector(380, 120, 100));
	Refresh(); TestFalse(TEXT("Wall hides the discovery square"), HUD->LootPrompt->IsVisible());
	WallBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Refresh(); TestTrue(TEXT("The discovery square appears when the obstruction is cleared"), IsPreview(Item));
	Item->SetActorLocation(FVector(160, 120, 100));
	Wall->Destroy();
	Camera->SetActorRotation(FRotator(0, 180, 0)); Controller->PlayerCameraManager->UpdateCamera(0.f);
	Refresh(); TestFalse(TEXT("Offscreen item hides prompt"), HUD->LootPrompt->IsVisible());
	Camera->SetActorRotation(FRotator(-5, 0, 0)); Controller->PlayerCameraManager->UpdateCamera(0.f);
	Refresh(); TestTrue(TEXT("Prompt returns when visible"), HUD->LootPrompt->IsVisible());
	const int32 BeforeCount = UPDInventoryComponent::FindForPawn(Pawn)->CountByItemId(Definition->ItemId);
	TestTrue(TEXT("Existing E interaction picks up displayed item"), Interaction->TryInteract());
	TestEqual(TEXT("Pickup grants the displayed stack exactly once"), UPDInventoryComponent::FindForPawn(Pawn)->CountByItemId(Definition->ItemId), BeforeCount + 5);
	Refresh(); TestFalse(TEXT("Picked up or destroyed item clears prompt"), HUD->LootPrompt->IsVisible());
	Box->SetActorLocation(FVector(150, 0, 100));
	Refresh(); TestTrue(TEXT("Remaining box prompt can return"), HUD->LootPrompt->IsVisible());
	Pawn->SetActorLocation(FVector(5000, 0, 100));
	Refresh(); TestFalse(TEXT("Moving outside discovery range clears the prompt"), HUD->LootPrompt->IsVisible());
	Pawn->SetActorLocation(FVector(0, 0, 100));
	auto* NPC = World->SpawnActor<APDServiceNPC>(FVector(80, 0, 100), FRotator::ZeroRotator);
	Refresh(); TestTrue(TEXT("NPC becomes actual E target"), Selected() == NPC);
	TestFalse(TEXT("HUD does not duplicate NPC prompt or choose loot behind it"), HUD->LootPrompt->IsVisible());
	if (!NPC->HasActorBegunPlay()) NPC->DispatchBeginPlay();
	auto* ActionComponent = FindObject<UWidgetComponent>(NPC, TEXT("PromptAction"));
	auto* Talk = ActionComponent ? Cast<UPDInteractionPromptWidget>(ActionComponent->GetUserWidgetObject()) : nullptr;
	if (!TestNotNull(TEXT("The NPC owns its screen-space action card"), Talk)) return false;
	// This offscreen world advances the prompt component manually. Keep the Slate tree alive
	// as the screen-space widget layer would between frames in an active game viewport.
	const TSharedRef<SWidget> TalkSlate = Talk->TakeWidget();
	auto* TalkKey = Cast<UPDInputKeyWidget>(PDNPCDesigner::FindWidget(Talk, TEXT("PromptKey")));
	if (!TestNotNull(TEXT("The spawned NPC mounts its authored keycap"), TalkKey)) return false;
	const auto RefreshNPC = [&] {
		static_cast<UActorComponent*>(NPC->GetPrompt())->TickComponent(.1f, LEVELTICK_All, nullptr);
		Renderer.DrawWidget(TalkSlate, FVector2D(600, 180));
	};
	RefreshNPC();
	TestTrue(TEXT("The targeted NPC's action card is visible in the world"), ActionComponent->IsVisible());
	TestTrue(TEXT("The targeted NPC offers the talk action"), Talk->IsPromptVisible());
	TestTrue(TEXT("The active NPC keyboard keycap is visible"), TalkKey->IsVisible());
	TestEqual(TEXT("The NPC displays the remapped keyboard key"), TalkKey->Key, EKeys::F);
	SetDevice(ECommonInputType::Gamepad);
	RefreshNPC();
	TestTrue(TEXT("The same NPC uses the local player's gamepad binding"), TalkKey->IsVisible() && TalkKey->Key == PadKey);
	Mappings->UnmapKey(InteractAction, PadKey);
	Input->RequestRebuildControlMappings(Immediate);
	RefreshNPC();
	TestTrue(TEXT("Removing the gamepad binding hides the NPC key while retaining the talk action"),
		Talk->IsPromptVisible() && !TalkKey->IsVisible());
	SetDevice(ECommonInputType::MouseAndKeyboard);
	RefreshNPC();
	TestTrue(TEXT("NPC restores the keyboard key when switching back"), TalkKey->IsVisible() && TalkKey->Key == EKeys::F);
	NPC->Destroy(); Box->Destroy();
	Refresh(); TestFalse(TEXT("No stale target after destruction"), HUD->LootPromptTarget.IsValid());

	auto* Gate = World->SpawnActor<APDFieldExitGate>(FVector(0, -308, 0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("Field extraction gate"), Gate)) return false;
	Gate->ExitId = TEXT("FieldGate_PromptTest");
	Gate->ConsoleHousing->SetMobility(EComponentMobility::Movable);
	Gate->ConsoleHousing->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Gate->ConsoleHousing->SetRelativeLocation(FVector(150, 308, 100));
	Gate->PushCap->SetRelativeLocation(FVector(99, 308, 127));
	Refresh();
	TestTrue(TEXT("Field console uses the same raid card as loot"), HUD->LootPromptTarget.Get() == Gate
		&& HUD->LootPrompt->IsPromptVisible() && HUD->LootPrompt->LootKeyText->IsVisible());
	TestEqual(TEXT("Console card names the gate"), HUD->LootPrompt->NameText->GetText().ToString(), FString(TEXT("필드 탈출구")));
	TestEqual(TEXT("Console card shows the activation action"), HUD->LootPrompt->ActionText->GetText().ToString(), FString(TEXT("탈출구 가동")));
	TestTrue(TEXT("Console that shows the common card is the E target"), Selected() == Gate);
	Capture(TEXT("FieldGate-720p.png"));
	Pawn->SetActorLocation(FVector(-700, 0, 100));
	Refresh();
	TestTrue(TEXT("An idle gate shows its card before the console is within reach"), HUD->LootPromptTarget.Get() == Gate
		&& HUD->LootPrompt->IsPromptVisible() && !HUD->LootPrompt->LootKeyText->IsVisible());
	TestEqual(TEXT("The early card still names the action"), HUD->LootPrompt->ActionText->GetText().ToString(), FString(TEXT("탈출구 가동")));
	HUD->RefreshFieldExitStatus(Pawn);
	TestFalse(TEXT("An idle gate has no status line"), HUD->FieldExitStatus.IsSet());
	Pawn->SetActorLocation(FVector(0, 0, 100));
	Refresh();
	TestTrue(TEXT("Common E interaction activates the displayed console"), Interaction->TryInteract());
	Refresh();
	TestFalse(TEXT("Activation hides the interaction card"), HUD->LootPrompt->IsVisible());
	HUD->RefreshFieldExitStatus(Pawn);
	TestTrue(TEXT("Charging shows the status line under the compass"), HUD->FieldExitStatus.IsSet() && HUD->FieldExitStatus->bCharging
		&& HUD->FieldExitStatus->Label.ToString() == TEXT("탈출구 충전 중") && HUD->FieldExitStatus->Meters == 0);
	// 테스트 월드는 틱하지 않아 가동 시각이 0이다. 탈출구가 읽는 월드 시계를 앞으로 돌린다.
	World->TimeSeconds += Gate->ActivationDuration + 1.0;
	HUD->RefreshFieldExitStatus(Pawn);
	TestTrue(TEXT("The open gate counts down the seconds left to pass"), HUD->FieldExitStatus.IsSet() && !HUD->FieldExitStatus->bCharging
		&& HUD->FieldExitStatus->Seconds == 14 && HUD->FieldExitStatus->Fraction > .9f && HUD->FieldExitStatus->Fraction < 1.f);
	Capture(TEXT("FieldGate-Open-720p.png"));
	Pawn->SetActorLocation(FVector(-3000, 0, 100));
	HUD->RefreshFieldExitStatus(Pawn);
	TestTrue(TEXT("A distant open gate adds its distance"), HUD->FieldExitStatus.IsSet() && HUD->FieldExitStatus->Meters == 30);
	Pawn->SetActorLocation(FVector(0, 0, 100));
	World->TimeSeconds += 15.0 + 1.0;
	HUD->RefreshFieldExitStatus(Pawn);
	TestFalse(TEXT("The line disappears once the gate closes"), HUD->FieldExitStatus.IsSet());
	Gate->Destroy();

	auto* Enemy = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(1500, 0, 100));
	if (!TestNotNull(TEXT("Attacker body"), Enemy)) return false;
	const auto MarkerOf = [&](const AActor* Attacker)
	{
		return HUD->AttackerMarkers.FindByPredicate([Attacker](const auto& Marker) { return Marker.Attacker.Get() == Attacker; });
	};
	TestTrue(TEXT("A hit by an enemy is remembered"), HUD->ShowAttackerMarker(Enemy));
	Refresh();
	TestTrue(TEXT("A visible attacker is marked above its head"), HUD->AttackerMarkers.Num() == 1 && MarkerOf(Enemy) && MarkerOf(Enemy)->bVisible);
	Capture(TEXT("AttackerMarker-720p.png"));
	if (UPDGameUserSettings* UserSettings = UPDGameUserSettings::Get())
	{
		const bool bPreviousEnemyMarkers = UserSettings->IsEnemyMarkersEnabled();
		UserSettings->SetEnemyMarkersEnabled(false);
		Refresh();
		TestTrue(TEXT("Turning enemy markers off in options hides every marker"), HUD->EnemyMarkers.IsEmpty() && MarkerOf(Enemy) && !MarkerOf(Enemy)->bVisible);
		UserSettings->SetEnemyMarkersEnabled(true);
		Refresh();
		TestTrue(TEXT("Turning enemy markers back on shows the remembered attacker again"), HUD->EnemyMarkers.Num() == 1 && MarkerOf(Enemy) && MarkerOf(Enemy)->bVisible);
		UserSettings->SetEnemyMarkersEnabled(bPreviousEnemyMarkers);
	}
	auto* CoverWall = World->SpawnActor<AStaticMeshActor>(FVector(700, 0, 100), FRotator::ZeroRotator);
	CoverWall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	CoverWall->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	CoverWall->SetActorScale3D(FVector(.2f, 8.f, 6.f));
	Refresh();
	TestTrue(TEXT("An attacker behind a wall is remembered but not drawn"), MarkerOf(Enemy) && !MarkerOf(Enemy)->bVisible);
	CoverWall->Destroy();
	Enemy->SetActorLocation(FVector(250, 0, 100));
	Refresh();
	TestTrue(TEXT("A close attacker is left unmarked so its head stays clear"), MarkerOf(Enemy) && !MarkerOf(Enemy)->bVisible);
	Enemy->SetActorLocation(FVector(1500, 0, 100));
	Refresh();
	TestTrue(TEXT("The marker returns when the attacker is in sight again"), MarkerOf(Enemy) && MarkerOf(Enemy)->bVisible);
	HUD->AdvanceAttackerMarkers(HUD->AttackerMarkerDuration * 3.f, Pawn);
	TestTrue(TEXT("An attacker in sight keeps its marker past the wait time"), MarkerOf(Enemy) && MarkerOf(Enemy)->bSeen && MarkerOf(Enemy)->bVisible);
	CoverWall = World->SpawnActor<AStaticMeshActor>(FVector(700, 0, 100), FRotator::ZeroRotator);
	CoverWall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	CoverWall->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	CoverWall->SetActorScale3D(FVector(.2f, 8.f, 6.f));
	Refresh();
	HUD->AdvanceAttackerMarkers(HUD->AttackerMarkerLostSightGrace * .5f, Pawn);
	TestTrue(TEXT("A seen attacker out of sight is hidden at once, only a flicker is remembered"), MarkerOf(Enemy) && !MarkerOf(Enemy)->bVisible);
	HUD->AdvanceAttackerMarkers(1.f, Pawn);
	TestTrue(TEXT("A seen attacker out of sight past the grace time is forgotten"), HUD->AttackerMarkers.IsEmpty());
	TestTrue(TEXT("A hit from an attacker behind cover is remembered"), HUD->ShowAttackerMarker(Enemy));
	Refresh();
	HUD->AdvanceAttackerMarkers(HUD->AttackerMarkerDuration - .5f, Pawn);
	TestTrue(TEXT("An unseen attacker waits for the full wait time"), MarkerOf(Enemy) && !MarkerOf(Enemy)->bSeen);
	TestTrue(TEXT("Another hit restarts the wait"), HUD->ShowAttackerMarker(Enemy) && MarkerOf(Enemy) && MarkerOf(Enemy)->OutOfSight == 0.f);
	HUD->AdvanceAttackerMarkers(HUD->AttackerMarkerDuration - .5f, Pawn);
	TestTrue(TEXT("The restarted wait keeps the marker"), MarkerOf(Enemy) != nullptr);
	HUD->AdvanceAttackerMarkers(1.f, Pawn);
	TestTrue(TEXT("An attacker never seen is forgotten after the wait time"), HUD->AttackerMarkers.IsEmpty());
	CoverWall->Destroy();
	TArray<AActor*> Extras;
	for (int32 Index = 1; Index <= 3; ++Index) Extras.Add(PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(1500, 200 * Index, 100)));
	HUD->ShowAttackerMarker(Enemy);
	for (AActor* Extra : Extras)
	{
		HUD->AdvanceAttackerMarkers(.1f, Pawn);
		HUD->ShowAttackerMarker(Extra);
	}
	TestTrue(TEXT("At most three attackers are kept, dropping the oldest"), HUD->AttackerMarkers.Num() == 3 && !MarkerOf(Enemy));
	for (AActor* Extra : Extras) Extra->Destroy();
	HUD->AdvanceAttackerMarkers(0.f, Pawn);
	TestTrue(TEXT("Destroyed attackers are forgotten"), HUD->AttackerMarkers.IsEmpty());
	HUD->ShowAttackerMarker(Enemy);
	TestTrue(TEXT("The attacker dies"), Enemy->GetHealthComponent()->Kill(Pawn, Pawn));
	Refresh();
	HUD->AdvanceAttackerMarkers(0.f, Pawn);
	TestTrue(TEXT("A killed attacker loses its marker at once"), HUD->AttackerMarkers.IsEmpty());
	Enemy->Destroy();

	// 맞지 않았어도 보이는 적에게 표식을 띄운다. 나를 모르면 주황, 나와 싸우면 빨강.
	FActorSpawnParameters EnemySpawn;
	EnemySpawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Seen = World->SpawnActor<APDBigOne>(FVector(2000, 0, 200), FRotator::ZeroRotator, EnemySpawn);
	if (!TestNotNull(TEXT("Visible enemy"), Seen)) return false;
	const auto EnemyMarkerOf = [&](const AActor* Target)
	{
		return HUD->EnemyMarkers.FindByPredicate([Target](const auto& Marker) { return Marker.Enemy.Get() == Target; });
	};
	const auto RescanSight = [&]() { HUD->NextEnemySightScan = 0.0; Refresh(); };
	RescanSight();
	TestTrue(TEXT("An enemy in sight is marked without hitting me"), EnemyMarkerOf(Seen) != nullptr);
	TestTrue(TEXT("An enemy that has not noticed me is not marked as fighting"), EnemyMarkerOf(Seen) && !EnemyMarkerOf(Seen)->bCombat);
	Capture(TEXT("EnemyMarker-Unaware-720p.png"));
	HUD->ShowAttackerMarker(Seen);
	Refresh();
	TestTrue(TEXT("An enemy that hit me is marked as fighting"), EnemyMarkerOf(Seen) && EnemyMarkerOf(Seen)->bCombat);
	TestEqual(TEXT("An attacker in sight is marked only once"), HUD->EnemyMarkers.Num(), 1);
	HUD->AttackerMarkers.Reset();
	CoverWall = World->SpawnActor<AStaticMeshActor>(FVector(700, 0, 100), FRotator::ZeroRotator);
	CoverWall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	CoverWall->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	CoverWall->SetActorScale3D(FVector(.2f, 8.f, 12.f));
	World->TimeSeconds += HUD->AttackerMarkerLostSightGrace + .1;
	RescanSight();
	TestTrue(TEXT("An enemy behind a wall is not marked"), EnemyMarkerOf(Seen) == nullptr);
	CoverWall->Destroy();
	Seen->SetActorLocation(FVector(HUD->EnemyMarkerMaxDistance + 1000.f, 0, 200));
	RescanSight();
	TestTrue(TEXT("An enemy beyond the marker distance is not marked"), EnemyMarkerOf(Seen) == nullptr);
	Seen->Destroy();
	RescanSight();
	TestTrue(TEXT("No enemy, no marker"), HUD->EnemyMarkers.IsEmpty());

	auto* CorpseBody = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(150, 0, 100));
	auto* Corpse = CorpseBody ? CorpseBody->GetCorpseLootComponent() : nullptr;
	if (!TestNotNull(TEXT("Corpse container"), Corpse)) return false;
	TestTrue(TEXT("Corpse is initialized"), Corpse->ServerBecomeCorpse());
	Refresh();
	TestTrue(TEXT("The corpse is the actual E target"), Selected() == CorpseBody);
	TestFalse(TEXT("Empty corpse does not show a card"), HUD->LootPrompt->IsVisible());
	CorpseBody->SetActorLocation(FVector(420, 0, 100));
	Refresh();
	TestFalse(TEXT("Empty corpse does not show a discovery square"), HUD->LootPrompt->IsVisible());
	UPDItemCatalog* CorpseCatalog = NewObject<UPDItemCatalog>();
	if (!TestTrue(TEXT("Corpse catalog configured"), CorpseCatalog->Initialize({Definition}, Error))) return false;
	Corpse->SetCatalogOverride(CorpseCatalog);
	FPDItemContainer CorpseContents = Corpse->GetContainer();
	if (!TestTrue(TEXT("One item is added to the corpse"),
		CorpseContents.TryAddAll(CorpseItem, *CorpseCatalog) == EPDItemContainerResult::Success)) return false;
	Corpse->ServerCommitContainer(MoveTemp(CorpseContents));
	Refresh();
	TestTrue(TEXT("A distant corpse with loot shows only the square"), IsPreview(CorpseBody));
	CorpseBody->SetActorLocation(FVector(150, 0, 100));
	Refresh();
	TestTrue(TEXT("Lootable corpse uses the same card"), HUD->LootPromptTarget.Get() == CorpseBody && HUD->LootPrompt->IsPromptVisible());
	TestEqual(TEXT("Corpse card uses the search action"), HUD->LootPrompt->ActionText->GetText().ToString(), FString(TEXT("조사")));
	Capture(TEXT("Corpse-720p.png"));
	TestTrue(TEXT("Existing E interaction opens the displayed corpse"), Interaction->TryInteract());
	TestTrue(TEXT("Server opened the corpse"), Commands->GetOpenedContainer() == Corpse);
	Commands->CloseContainer();
	Corpse->ServerCommitContainer(FPDItemContainer(Corpse->GetContainer().GetSlotCapacity(), FPDItemContainer::UnlimitedWeight));
	Refresh();
	TestFalse(TEXT("Removing the last item clears the corpse prompt"), HUD->LootPrompt->IsVisible());

	auto* Attacker = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0, 500, 100));
	if (!TestNotNull(TEXT("Damage source"), Attacker)) return false;
	auto& VictimAbilitySystem = *Pawn->GetPDAbilitySystemComponent();
	auto& AttackerAbilitySystem = *Attacker->GetPDAbilitySystemComponent();
	TestTrue(TEXT("Damage without an attack origin is applied"), UPDGE_Damage::ApplyDamage(VictimAbilitySystem, VictimAbilitySystem, 1.f, nullptr));
	TestTrue(TEXT("Unknown origin shows no directional indicator"), HUD->DamageDirections.IsEmpty());
	TestTrue(TEXT("Unknown origin uses the fallback camera flash"), Controller->PlayerCameraManager->bEnableFading);
	TestTrue(TEXT("Directed damage is applied in the same frame"), UPDGE_Damage::ApplyDamage(AttackerAbilitySystem, VictimAbilitySystem, 1.f, Attacker));
	TestFalse(TEXT("A directional indicator clears the fallback flash in the same frame"), Controller->PlayerCameraManager->bEnableFading);
	if (TestEqual(TEXT("Victim HUD receives one direction"), HUD->DamageDirections.Num(), 1))
	{
		TestTrue(TEXT("The recorded direction points back to the attack"), HUD->DamageDirections[0].WorldDirection.Equals(FVector2D(0, 1), .01));
	}
	UPDGE_Damage::ApplyDamage(AttackerAbilitySystem, VictimAbilitySystem, 1.f, Attacker);
	TestEqual(TEXT("Multiple hits from the same side produce a single indicator"), HUD->DamageDirections.Num(), 1);
	const auto CheckRenderedDirection = [&](bool bLeft)
	{
		FImage Frame;
		if (!TestTrue(TEXT("Directional HUD frame can be read"), FImageUtils::GetRenderTargetImage(RenderTarget, Frame) &&
			Frame.Format == ERawImageFormat::BGRA8)) return;
		const auto Pixels = Frame.AsBGRA8();
		const int32 ShortSide = FMath::Min(Frame.SizeX, Frame.SizeY);
		const FIntPoint Center(Frame.SizeX / 2, Frame.SizeY / 2);
		// 표시는 짧은 변의 13%(맞은 직후 최대 1.18배)에 놓이고, 끝은 1.3% 더 나가며, 날개는 5.5%(×1.18)까지 퍼진다.
		const int32 InnerRadius = ShortSide * 10 / 100;
		const int32 OuterRadius = ShortSide * 175 / 1000;
		const int32 HalfHeight = ShortSide * 75 / 1000;
		int32 MarkerPixels = 0;
		int32 UnexpectedPixels = 0;
		int32 TipDistance = 0;
		int32 WingDistance = 0;
		for (int32 Y = Center.Y - ShortSide / 8; Y < Center.Y + ShortSide / 8; ++Y)
		{
			const int32 FromCenterLine = FMath::Abs(Y - Center.Y);
			for (int32 X = 0; X < Frame.SizeX; ++X)
			{
				const FColor& Pixel = Pixels[Y * Frame.SizeX + X];
				if (Pixel.R <= 120 || Pixel.R <= Pixel.G * 2 || Pixel.R <= Pixel.B * 2) continue;
				const int32 FromReticle = bLeft ? Center.X - X : X - Center.X;
				if (FromReticle < InnerRadius || FromReticle > OuterRadius || FromCenterLine > HalfHeight)
				{
					++UnexpectedPixels;
					continue;
				}
				++MarkerPixels;
				if (FromCenterLine <= ShortSide / 240) TipDistance = FMath::Max(TipDistance, FromReticle);
				if (FromCenterLine >= ShortSide / 60) WingDistance = FMath::Max(WingDistance, FromReticle);
			}
		}
		TestTrue(TEXT("Red damage marker renders beside the reticle on the camera-relative side"), MarkerPixels > 16);
		TestTrue(TEXT("The central tip points farther outward than the wings"),
			WingDistance > 0 && TipDistance > WingDistance + ShortSide / 240);
		TestEqual(TEXT("The marker stays compact and clear of the center, opposite side, and screen edges"), UnexpectedPixels, 0);
	};
	// 꺾쇠는 WBP 부품이라 틱에서 자리를 잡는다. 시험 렌더러는 위젯 틱을 보장하지 않으므로 직접 한 번 맞춘다.
	HUD->RefreshDamageDirectionWidgets(HUD->GetPaintSpaceGeometry());
	// 에디터를 막 켠 첫 실행에서는 꺾쇠 텍스처가 아직 비동기 컴파일 중이라 슬레이트가 그리지 않는다. 컴파일을 끝낸 뒤 찍는다.
	FAssetCompilingManager::Get().FinishAllCompilation();
	Refresh();
	FlushRenderingCommands();
	Capture(TEXT("DamageRight-720p.png"));
	CheckRenderedDirection(false);
	Camera->SetActorRotation(FRotator(0, 180, 0));
	Controller->PlayerCameraManager->UpdateCamera(0.f);
	HUD->RefreshDamageDirectionWidgets(HUD->GetPaintSpaceGeometry());
	Capture(TEXT("DamageLeft-720p.png"));
	CheckRenderedDirection(true);
	TestTrue(TEXT("Directed damage is applied on a new frame"), UPDGE_Damage::ApplyDamage(AttackerAbilitySystem, VictimAbilitySystem, 1.f, Attacker));
	TestFalse(TEXT("A directed hit on its own does not start a full-screen flash"), Controller->PlayerCameraManager->bEnableFading);
	HUD->AdvanceDamageDirections(HUD->DamageDirectionDuration);
	TestTrue(TEXT("The directional indicator expires"), HUD->DamageDirections.IsEmpty());
	Controller->UnPossess(); Refresh(); TestFalse(TEXT("No pawn clears prompt"), HUD->LootPrompt->IsVisible());
	UI->PlayerControllerChanged(nullptr);
	return true;
}

#endif
