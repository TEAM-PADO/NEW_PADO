#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/PDStationHUDWidget.h"
#include "UI/Station/PDStationPreparationView.h"
#include "UI/Station/PDStationPreparationDoor.h"
#include "UI/Station/PDStationChoiceButton.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "Blueprint/WidgetTree.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Layout/WidgetPath.h"
#include "Components/Button.h"
#include "Components/VerticalBox.h"
#include "Components/ScrollBox.h"
#include "Camera/CameraActor.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "UObject/UnrealType.h"
#include "NPC/PDNPCPromptComponent.h"
#include "Slate/WidgetRenderer.h"
#include "ImageUtils.h"
#include "Serialization/BufferArchive.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SNullWidget.h"
#include "Slate/SceneViewport.h"
#include "Widgets/SViewport.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "EnhancedPlayerInput.h"
#include "EnhancedInputComponent.h"
#include "AssetCompilingManager.h"
#include "NPC/Service/PDServiceComponent.h"

namespace PDInventoryControlsTests { bool Capture(const TSharedRef<SWidget>& Slate,const TCHAR* Name,FVector2D Size); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationPrepTest,"PADO.UI.Station.Preparation",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDStationPrepTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	FWorldContext* Context=nullptr;
	UWorld* World=PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if(!TestNotNull(TEXT("World"),World))return false;
	auto* VM=NewObject<UPDStationViewModel>(); VM->AddToRoot();
	ON_SCOPE_EXIT {VM->DeinitializeViewModel(); VM->RemoveFromRoot(); PDTestWorldUtils::DestroyTestWorld(World);};
	auto* State=World->SpawnActor<APDStationGameState>(); World->SetGameState(State);
	auto* Player=PDCharacterTestUtils::SpawnPlayerState(World);
	auto* Guest=PDCharacterTestUtils::SpawnPlayerState(World);
	VM->StationState=State; VM->bInStation=true; VM->bLocalHost=true; VM->Phase=EPDStationPhase::StationOpen;
	FPDStationSnapshot RegionSnapshot;
	FPDStationRegionState CoreRegion; CoreRegion.Access.RegionId=TEXT("CityHall"); CoreRegion.DisplayName=FText::FromString(TEXT("바스타티아 거주구역"));
	CoreRegion.bIsAvailable=true; CoreRegion.Access.Code=EPDRegionAccessCode::ProfileNotReady;
	RegionSnapshot.Regions.Add(CoreRegion); RegionSnapshot.SelectedRegionId=CoreRegion.Access.RegionId;
	VM->RefreshRegions(RegionSnapshot);
	FPDStationMemberView Local; Local.PlayerState=Player; Local.bLocal=Local.bHost=true; Local.Name=FText::FromString(TEXT("나")); VM->Members.Add(Local);
	FPDStationMemberView Other; Other.PlayerState=Guest; Other.Name=FText::FromString(TEXT("동료")); Other.bReady=true; VM->Members.Add(Other);
	auto* Screen=CreateWidget<UPDStationPrepWidget>(World); Screen->ViewModel=VM;
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Screen,false);
	const auto Slate=Screen->TakeWidget(); Screen->Refresh();
	if(Screen->MapButton->bUseAuthoredInteractionFx)
	{
		const auto* Effect=CastChecked<UImage>(Screen->MapButton->GetWidgetFromName(TEXT("FX_Interaction")));
		TestTrue(TEXT("Map accent image stores state without drawing a second effect"),Effect->GetBrush().DrawAs==ESlateBrushDrawType::NoDrawType);
		Screen->MapButton->SetConfirmed(false);
		auto* Frame=CastChecked<UBorder>(Screen->MapButton->GetWidgetFromName(TEXT("Outline")));
		const auto RestingFrame=Frame->Background;
		const auto Input=Screen->MapButton->GetRootWidget()->TakeWidget()->GetChildren()->GetChildAt(0);
		Input->OnMouseEnter(FGeometry(),FPointerEvent());Screen->MapButton->TakeWidget()->OnMouseEnter(FGeometry(),FPointerEvent());
		TestTrue(TEXT("Map hover does not add a second static highlight"),Frame->Background==RestingFrame);
		PDUIAccent::Paint(*Screen->MapButton,TEXT("FX_Interaction"),1.f,0.f,1.f);
		PDInventoryControlsTests::Capture(Slate,TEXT("Map-ExteriorHover.png"),FVector2D(1206,748));
		Input->OnMouseLeave(FPointerEvent());Screen->MapButton->TakeWidget()->OnMouseLeave(FPointerEvent());
	}
	TestNotNull(TEXT("Preparation uses an actual shared authored child view"),Screen->PreparationView.Get());
	TestTrue(TEXT("The main map card belongs to the authored view"),Screen->PreparationView->GetWidgetFromName(TEXT("MapButton"))==Screen->MapButton);
	TestNull(TEXT("Character chooser is absent from the authored view"),Screen->PreparationView->GetWidgetFromName(TEXT("CharacterPicker")));
	TestNotNull(TEXT("Map atlas remains included"),Screen->PreparationAtlas.Get());
	auto* Thumbnail=Cast<UImage>(Screen->MapButton->GetWidgetFromName(TEXT("Art")));
	if (TestNotNull(TEXT("Thumbnail uses the authored Image"),Thumbnail))
	{
		TestTrue(TEXT("Thumbnail preserves the existing atlas texture"),Thumbnail->GetBrush().GetResourceObject()==Screen->PreparationAtlas.Get());
		TestTrue(TEXT("Native rounded image drawing clips the thumbnail corners"),Thumbnail->GetBrush().DrawAs==ESlateBrushDrawType::RoundedBox);
	}
	TestNull(TEXT("Card content does not depend on a separate retained render target"),Screen->MapButton->GetWidgetFromName(TEXT("RoundedContent")));
	TestFalse(TEXT("Unavailable region prevents departure"),Screen->ReadyButton->GetIsEnabled());
	TestEqual(TEXT("Host uses departure rather than a ready button"),FindFProperty<FTextProperty>(UPDButtonBase::StaticClass(),TEXT("ButtonText"))->GetPropertyValue_InContainer(Screen->ReadyButton).ToString(),UPDStationViewModel::Text(TEXT("Station.Button.Depart")).ToString());
	auto* MapInput=Cast<UButton>(Screen->MapButton->WidgetTree->RootWidget);
	if(!TestNotNull(TEXT("Map card has a real CommonUI input button"),MapInput))return false;
	MapInput->OnClicked.Broadcast();
	if(!TestNotNull(TEXT("Map button input opens the region picker"),Screen->RegionPicker.Get()))return false;
	TestFalse(TEXT("Unavailable region remains disabled"),Screen->RegionCards[0]->GetIsEnabled());
	TestFalse(TEXT("Picker blocks underlying departure interaction"),Screen->MainPanel->GetIsEnabled());
	Screen->NativeOnHandleBackAction(); TestNull(TEXT("Back closes picker first"),Screen->RegionPicker.Get());
	TestTrue(TEXT("Picker close restores input"),Screen->MainPanel->GetIsEnabled());
	VM->bLocalHost=false; Screen->Refresh();
	TestTrue(TEXT("Guest has no ready window button"),Screen->ReadyButton->GetVisibility()==ESlateVisibility::Collapsed);
	TestEqual(TEXT("Guest sees region access failure before preparing"),Screen->SelectionHint->GetText().ToString(),VM->GetRegions()[0].UnavailableReason.ToString());
	MapInput->OnClicked.Broadcast(); TestNotNull(TEXT("Guest can browse regions through map button input"),Screen->RegionPicker.Get());
	for(const auto& Card:Screen->RegionCards)TestFalse(TEXT("Guest cannot change region"),Card->GetIsEnabled());
	Screen->CloseRegionPicker(); VM->bLocalHost=true; Screen->Refresh();
	const auto Capture=[](const TSharedRef<SWidget>& Content,FVector2D Size,const TCHAR* File){PDInventoryControlsTests::Capture(Content,File,Size);};
	Capture(Slate,FVector2D(1600,900),TEXT("Preparation-900p.png")); Capture(Slate,FVector2D(1280,720),TEXT("Preparation-720p.png"));
	Screen->OpenRegionPicker(); Capture(Slate,FVector2D(1600,900),TEXT("RegionPicker-900p.png")); Screen->CloseRegionPicker();
	Screen->ViewModel=nullptr;
	auto* Reopened=CreateWidget<UPDStationPrepWidget>(World); Reopened->ViewModel=VM;
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Reopened,false);
	const auto ReopenedSlate=Reopened->TakeWidget(); Reopened->Refresh();
	TestEqual(TEXT("Reopening reads current core region"),Reopened->RegionOptions()[0].Id,CoreRegion.Access.RegionId);
	Reopened->ViewModel=nullptr;
	// Real common interaction checks: range, membership, ready cancellation access and phase.
	auto* Pawn=PDCharacterTestUtils::SpawnPlayerCharacter(World);
	auto* Controller=World->SpawnActor<APDPlayerController>(); Controller->PlayerState=Pawn->GetPlayerState(); Controller->Possess(Pawn);
	auto* Snapshot=FindFProperty<FStructProperty>(APDStationGameState::StaticClass(),TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(State);
	Snapshot->Participants.AddDefaulted_GetRef().PlayerState=Controller->PlayerState;
	auto* Door=World->SpawnActor<APDStationPreparationDoor>(FVector(0,120,0),FRotator::ZeroRotator);
	for (const auto& Entry : {TPair<FText,FString>(Door->Prompt->ResolveName(),TEXT("Station.Door.Name")), TPair<FText,FString>(Door->Prompt->ResolveAction(),TEXT("Station.Door.Action"))})
	{
		FName TableId; FString Key;
		TestTrue(TEXT("Door prompt is a string-table reference"),FTextInspector::GetTableIdAndKey(Entry.Key,TableId,Key));
		TestEqual(TEXT("Door prompt comes from ST_Station"),TableId,FName(TEXT("/Game/PADO/UI/Localization/ST_Station.ST_Station")));
		TestEqual(TEXT("Door prompt keeps its translation key"),Key,Entry.Value);
	}
	FPDInteractionContextStruct Interaction; Interaction.Instigator=Pawn;
	TestTrue(TEXT("Nearby camp member can interact with door"),Door->CanInteract_Implementation(Interaction));
	TestTrue(TEXT("Door dispatches existing client opening RPC"),Door->Interact_Implementation(Interaction));
	Snapshot->Participants.Last().bReady=true; TestTrue(TEXT("Ready players can reopen to cancel"),Door->CanInteract_Implementation(Interaction));
	Snapshot->Phase=EPDStationPhase::TravellingToRaid; TestFalse(TEXT("Door blocked during travel"),Door->CanInteract_Implementation(Interaction));
	Snapshot->Phase=EPDStationPhase::StationOpen; Pawn->SetActorLocation(FVector(5000,0,0)); TestFalse(TEXT("Distant door request rejected"),Door->CanInteract_Implementation(Interaction));
	// Menu stations keep the real region state but separate preview from confirmation.
	auto* MenuCamera=World->SpawnActor<ACameraActor>(); MenuCamera->Tags.Add(TEXT("PD.Station.HubCamera"));
	VM->Phase=EPDStationPhase::StationOpen;
	auto* MenuScreen=CreateWidget<UPDStationPrepWidget>(World); MenuScreen->ViewModel=VM;
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(MenuScreen,false);
	const auto MenuSlate=MenuScreen->TakeWidget(); MenuScreen->Refresh();
	TestTrue(TEXT("A menu station opens destination selection"),MenuScreen->bMenuDepartureFlow);
	TestNotNull(TEXT("Destination confirmation is authored in WBP"),MenuScreen->PreparationView->GetWidgetFromName(TEXT("DepartureConfirmButton")));
	TestNull(TEXT("The menu route does not show the old preparation map card"),MenuScreen->PreparationView->GetWidgetFromName(TEXT("MapButton")));
	if(TestTrue(TEXT("Destination list has its actual region card"),!MenuScreen->RegionCards.IsEmpty()))
	{
		auto* Card=MenuScreen->RegionCards[0].Get();
		auto* Frame=CastChecked<UBorder>(Card->GetWidgetFromName(TEXT("Outline")));
		const auto RestingFrame=Frame->Background;
		const auto Input=Card->GetRootWidget()->TakeWidget()->GetChildren()->GetChildAt(0);
		Input->OnMouseEnter(FGeometry(),FPointerEvent());Card->TakeWidget()->OnMouseEnter(FGeometry(),FPointerEvent());
		TestTrue(TEXT("Destination hover preserves the authored base frame"),Frame->Background==RestingFrame);
		PDUIAccent::Paint(*Card,TEXT("FX_Interaction"),1.f,0.f,1.f);
		const float DPI=GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(1206,748));
		PDInventoryControlsTests::Capture(SNew(SDPIScaler).DPIScale(DPI)[MenuSlate],TEXT("Destination-ExteriorHover-1206x748.png"),FVector2D(1206,748));
		Input->OnMouseLeave(FPointerEvent());Card->TakeWidget()->OnMouseLeave(FPointerEvent());
	}
	const FName BeforePreview=VM->GetSelectedRegionId();
	MenuScreen->PreviewDepartureRegion(CoreRegion.Access.RegionId);
	TestEqual(TEXT("Preview does not commit the server destination"),VM->GetSelectedRegionId(),BeforePreview);
	TestEqual(TEXT("Real participants populate the menu"),MenuScreen->MemberList->GetChildrenCount(),VM->GetMembers().Num());
	TestEqual(TEXT("A preview opens its detail card"),MenuScreen->PreparationView->GetWidgetFromName(TEXT("DepartureDetailPanel"))->GetVisibility(),ESlateVisibility::SelfHitTestInvisible);
	// Render the authored detail card with four connected-member fixture rows.
	// This verifies presentation capacity, not multiplayer admission or replication.
	for (const TCHAR* Name : {TEXT("세 번째 참가자"),TEXT("네 번째 참가자")})
	{
		FPDStationMemberView Member; Member.Name=FText::FromString(Name); VM->Members.Add(Member);
	}
	MenuScreen->Refresh();
	TestEqual(TEXT("Four participant rows fit the authored list"),MenuScreen->MemberList->GetChildrenCount(),4);
	for (const FVector2D Size : {FVector2D(1920,1080),FVector2D(1024,768),FVector2D(1920,1200),FVector2D(2560,1080)})
	{
		const FString File=FString::Printf(TEXT("Departure-FourMembers-%dx%d.png"),int32(Size.X),int32(Size.Y));
		const float Scale=GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(int32(Size.X),int32(Size.Y)));
		const TSharedRef<SWidget> ViewportContent=SNew(SDPIScaler).DPIScale(Scale)[MenuSlate];
		Capture(ViewportContent,Size,*File);
	}
	MenuScreen->NativeOnHandleBackAction();
	TestTrue(TEXT("First Back clears destination detail"),MenuScreen->PreviewDepartureRegionId.IsNone());
	TestEqual(TEXT("Detail closes before leaving the map"),MenuScreen->PreparationView->GetWidgetFromName(TEXT("DepartureDetailPanel"))->GetVisibility(),ESlateVisibility::Collapsed);
	MenuScreen->ViewModel=nullptr;
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationDoorUITest,"PADO.UI.Station.DoorOpensPreparation",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDStationDoorUITest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance=NewObject<UGameInstance>(GEngine); Instance->AddToRoot(); Instance->InitializeStandalone();
	UWorld* World=Instance->GetWorld();
	auto* Viewport=NewObject<UGameViewportClient>(GEngine); Instance->GetWorldContext()->GameViewport=Viewport;
	Viewport->Init(*Instance->GetWorldContext(),Instance,false);
	const TSharedRef<SViewport> ViewportWidget=SNew(SViewport);
	TSharedPtr<FSceneViewport> Scene=Viewport->CreateViewport(ViewportWidget); Viewport->Viewport=Scene.Get();
	ON_SCOPE_EXIT {Instance->Shutdown(); Viewport->Viewport=nullptr; Scene.Reset(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); Instance->RemoveFromRoot();};
	FString Error; ULocalPlayer* Player=Instance->CreateLocalPlayer(0,Error,false);
	if(!TestNotNull(TEXT("Local player"),Player))return false;
	World->InitializeActorsForPlay(FURL());
	auto* Pawn=PDCharacterTestUtils::SpawnPlayerCharacter(World);
	auto* Controller=World->SpawnActor<APDPlayerController>();
	Controller->Player=Player; Player->PlayerController=Controller; Controller->SetAsLocalPlayerController();
	Controller->PlayerInput=NewObject<UEnhancedPlayerInput>(Controller);
	Controller->InputComponent=NewObject<UEnhancedInputComponent>(Controller);
	Controller->PlayerState=Pawn->GetPlayerState(); Controller->Possess(Pawn);
	Controller->DispatchBeginPlay();
	auto* State=World->SpawnActor<APDStationGameState>(); World->SetGameState(State);
	auto* Snapshot=FindFProperty<FStructProperty>(APDStationGameState::StaticClass(),TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(State);
	auto& Member=Snapshot->Participants.AddDefaulted_GetRef(); Member.PlayerState=Controller->PlayerState; Member.bHost=true;
	auto* UI=Player->GetSubsystem<UPDUISubsystem>(); UI->PlayerControllerChanged(Controller);
	if(!TestNotNull(TEXT("Real primary layout"),UI->GetPrimaryLayout()))return false;
	TestTrue(TEXT("Existing P action is bound to the real input component"),UI->StationPrepBindingHandle!=0);
	UI->GetPrimaryLayout()->GetLayerStack(EPDUILayer::Menu)->SetTransitionDuration(0.f);
	auto* Door=World->SpawnActor<APDStationPreparationDoor>(FVector(0,120,0),FRotator::ZeroRotator);
	FPDInteractionContextStruct Interaction; Interaction.Instigator=Pawn;
	TestTrue(TEXT("Door interaction accepted"),Door->Interact_Implementation(Interaction));
	auto* Stack=UI->GetPrimaryLayout()->GetLayerStack(EPDUILayer::Menu);
	auto* Screen=Cast<UPDStationPrepWidget>(Stack->GetActiveWidget());
	if(!TestNotNull(TEXT("Owning client RPC opens actual preparation screen"),Screen))return false;
	Door->Interact_Implementation(Interaction);
	TestTrue(TEXT("Repeated door interaction never stacks another preparation window"),Stack->GetActiveWidget()==Screen);
	TestFalse(TEXT("Preparation key shares duplicate-window guard"),UI->OpenStationPreparation());
	TestEqual(TEXT("Existing menu input config is retained"),FindFProperty<FEnumProperty>(UPDActivatableWidget::StaticClass(),TEXT("InputMode"))->GetUnderlyingProperty()->GetSignedIntPropertyValue(FindFProperty<FEnumProperty>(UPDActivatableWidget::StaticClass(),TEXT("InputMode"))->ContainerPtrToValuePtr<void>(Screen)),static_cast<int64>(EPDUIInputMode::Menu));
	UI->RemoveWidget(Screen);
	UI->HandleStationPrepAction();
	TestNull(TEXT("Host P never opens another preparation window"),Stack->GetActiveWidget());
	Snapshot->Participants[0].bHost=false; State->OnStationStateChanged.Broadcast();
	UI->HandleStationPrepAction();
	TestNull(TEXT("Guest P never opens a ready window"),Stack->GetActiveWidget());
	TestFalse(TEXT("Rejected P request reports a HUD notice"),UI->FindOrCreateViewModel<UPDStationViewModel>()->GetNoticeText().IsEmpty());

	// Use the authored menu hub and its real inventory stack in the same local station.
	auto* Camera = World->SpawnActor<ACameraActor>();
	Camera->Tags.Add(TEXT("PD.Station.HubCamera"));
	Controller->SpawnPlayerCameraManager();
	UI->GetPrimaryLayout()->GetLayerStack(EPDUILayer::HUD)->SetTransitionDuration(0.f);
	UClass* HubClass = LoadClass<UPDStationHUDWidget>(nullptr, TEXT("/Game/PADO/UI/Station/WBP_StationHub.WBP_StationHub_C"));
	auto* Hub = Cast<UPDStationHUDWidget>(UI->PushWidgetToLayer(EPDUILayer::HUD, HubClass));
	if (!TestNotNull(TEXT("Authored station hub"), Hub)) return false;
	const TSharedRef<SWidget> HubSlate = Hub->TakeWidget();
	TestTrue(TEXT("The hub is active on the HUD stack"), Hub->IsActivated());
	TestTrue(TEXT("First activation explicitly targets the focusable hub"), Hub->GetDesiredFocusTarget() == Hub && HubSlate->SupportsKeyboardFocus());
	TestTrue(TEXT("The hub background can receive blank clicks"), Hub->GetVisibility() == ESlateVisibility::Visible &&
		Hub->GetRootWidget() && Hub->GetRootWidget()->GetVisibility() == ESlateVisibility::Visible);
	auto* HomeTab=CastChecked<UPDButtonBase>(Hub->GetWidgetFromName(TEXT("HubHomeButton")));
	auto* TradersTab=CastChecked<UPDButtonBase>(Hub->GetWidgetFromName(TEXT("HubTradersButton")));
	const auto* NavStyle=TradersTab->GetStyle();
	TestTrue(TEXT("Only selection draws the top menu capsule"),NavStyle->NormalHovered.DrawAs==ESlateBrushDrawType::NoDrawType && NavStyle->SelectedHovered==NavStyle->SelectedBase);
	TestFalse(TEXT("The selected capsule does not receive a second accent ring"),TradersTab->bUseAuthoredInteractionFx);
	const auto* TraderLabel=CastChecked<UTextBlock>(TradersTab->GetWidgetFromName(TEXT("Text_Label")));
	const auto IdleInk=TraderLabel->GetColorAndOpacity();
	// CommonUI's internal UButton wraps its Slate button in a sizing box.
	// Enter both the real button and its owning UserWidget, as a routed pointer path does.
	const auto TraderInput=TradersTab->GetRootWidget()->TakeWidget()->GetChildren()->GetChildAt(0);
	TraderInput->OnMouseEnter(TradersTab->GetCachedGeometry(),FPointerEvent());
	TradersTab->TakeWidget()->OnMouseEnter(TradersTab->GetCachedGeometry(),FPointerEvent());
	TestTrue(TEXT("The input fixture reaches CommonUI's real hover state"),TradersTab->IsHovered());
	TestTrue(TEXT("Hovering traders keeps home selected"),HomeTab->GetSelected() && !TradersTab->GetSelected());
	TestTrue(TEXT("Hover uses the brighter authored text style"),TraderLabel->GetColorAndOpacity()!=IdleInk);
	PDInventoryControlsTests::Capture(HubSlate,TEXT("Hub-Home-Hover.png"),FVector2D(1920,1080));
	TraderInput->OnMouseLeave(FPointerEvent());
	TradersTab->TakeWidget()->OnMouseLeave(FPointerEvent());
	TestTrue(TEXT("Leaving traders restores the authored idle text"),TraderLabel->GetColorAndOpacity()==IdleInk);
	TradersTab->OnClicked().Broadcast();
	TestTrue(TEXT("Clicking traders moves the selected capsule"),!HomeTab->GetSelected() && TradersTab->GetSelected());
	PDInventoryControlsTests::Capture(HubSlate,TEXT("Hub-Traders-Selected.png"),FVector2D(1920,1080));
	HomeTab->OnClicked().Broadcast();
	auto* Service=Controller->FindComponentByClass<UPDServiceComponent>();
	auto* Runtime=FindFProperty<FStructProperty>(UPDServiceComponent::StaticClass(),TEXT("RuntimeState"))->ContainerPtrToValuePtr<FPDServiceRuntimeState>(Service);
	const auto OriginalProgress=*Runtime;
	auto* Objectives=Cast<UVerticalBox>(Hub->GetWidgetFromName(TEXT("HubObjectiveList")));
	if (!TestNotNull(TEXT("Authored home quest list"), Objectives)) return false;
	const auto FirstObjectiveButton = [&]() -> UPDButtonBase*
	{
		auto* Row = Objectives->GetChildAt(0);
		return Row ? Cast<UPDButtonBase>(PDUIAuthored::FindDescendant(*Row, TEXT("HubObjectiveButton"))) : nullptr;
	};
	const FName FirstReturnId(TEXT("Quest_FirstReturn"));
	const auto FirstReturnTitle = UPDServiceViewModel::Text(TEXT("Quest.Quest_FirstReturn.Title"));
	Runtime->CompletedQuests.Reset();
	Runtime->AcceptedQuests.Reset();
	Runtime->QuestObjectives.Reset();
	Service->OnRuntimeChanged.Broadcast();
	const auto* EmptyRow = FirstObjectiveButton();
	if (!TestNotNull(TEXT("Home keeps a generic hint when no quest is accepted"), EmptyRow)) return false;
	const auto* EmptyLabel = Cast<UTextBlock>(EmptyRow->GetWidgetFromName(TEXT("Text_Label")));
	TestTrue(TEXT("An unaccepted First Return is absent from Home"), EmptyLabel && !EmptyLabel->GetText().EqualTo(FirstReturnTitle) && !EmptyRow->GetIsEnabled());

	Runtime->AcceptedQuests.Add(FirstReturnId);
	Service->OnRuntimeChanged.Broadcast();
	auto* Accepted = FirstObjectiveButton();
	if (!TestNotNull(TEXT("An accepted quest has a home row"), Accepted)) return false;
	const auto* AcceptedLabel = Cast<UTextBlock>(Accepted->GetWidgetFromName(TEXT("Text_Label")));
	auto* Dot = Cast<UImage>(Accepted->GetWidgetFromName(TEXT("FX_QuestNotification")));
	TestTrue(TEXT("Accepted First Return is listed"), AcceptedLabel && AcceptedLabel->GetText().EqualTo(FirstReturnTitle));
	if (!TestNotNull(TEXT("Home quest uses the authored notification brush"), Dot)) return false;
	TestEqual(TEXT("An unfinished quest has no dot"), Dot->GetVisibility(), ESlateVisibility::Collapsed);
	auto& Goal = Runtime->QuestObjectives.AddDefaulted_GetRef();
	Goal.QuestId = FirstReturnId;
	Goal.ObjectiveId = TEXT("ExtractFirstReturn");
	Goal.Count = 1;
	Service->OnRuntimeChanged.Broadcast();
	auto* Ready = FirstObjectiveButton();
	Dot = Ready ? Cast<UImage>(Ready->GetWidgetFromName(TEXT("FX_QuestNotification"))) : nullptr;
	if (!TestNotNull(TEXT("Ready quest keeps the notification brush"), Dot)) return false;
	TestEqual(TEXT("Only a report-ready quest displays its dot"), Dot->GetVisibility(), ESlateVisibility::HitTestInvisible);
	if (auto* Marker = Dot->GetDynamicMaterial())
		TestEqual(TEXT("The home notification uses the yellow dot style"), Marker->K2_GetScalarParameterValue(TEXT("Ready")), 0.f);
	else AddError(TEXT("Home notification material is missing"));
	Runtime->CompletedQuests.Add(FirstReturnId);
	Service->OnRuntimeChanged.Broadcast();
	TestTrue(TEXT("Reporting the quest removes its home row"), FirstObjectiveButton() && !FirstObjectiveButton()->GetIsEnabled());

	Runtime->CompletedQuests.Reset();
	Runtime->AcceptedQuests={TEXT("Quest_FirstAmmo"),TEXT("Quest_Rifle"),TEXT("Quest_Sniper"),TEXT("Quest_Rifle")};
	Service->OnRuntimeChanged.Broadcast();
	TestEqual(TEXT("Every active quest is shown once"),Objectives->GetChildrenCount(),3);
	Service->OnRuntimeChanged.Broadcast();
	TestEqual(TEXT("Data refresh never duplicates active quest rows"),Objectives->GetChildrenCount(),3);
	Runtime->AcceptedQuests=Service->GetServiceQuests()->GetRowNames();
	Service->OnRuntimeChanged.Broadcast();
	auto* ObjectiveScroll=Cast<UScrollBox>(Hub->GetWidgetFromName(TEXT("HubObjectiveScroll")));
	if(!TestNotNull(TEXT("Home quest overflow has a scroll viewport"),ObjectiveScroll) || !Objectives) return false;
	TestEqual(TEXT("Large home quest list retains every accepted quest"),Objectives->GetChildrenCount(),Runtime->AcceptedQuests.Num());
	for(const FIntPoint Size:{FIntPoint(1920,1080),FIntPoint(1206,748)})
	{
		const float DPI=GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Size);
		const auto PreviousParent=HubSlate->GetParentWidget();
		const auto Content=SNew(SBox)[HubSlate];
		const TSharedRef<SWidget> Scaled=SNew(SDPIScaler).DPIScale(DPI)[Content];
		PDInventoryControlsTests::Capture(Scaled,*FString::Printf(TEXT("Hub-DPI-%dx%d.png"),Size.X,Size.Y),FVector2D(Size));
		TestTrue(TEXT("Long quest list has content below its viewport"),ObjectiveScroll->GetScrollOffsetOfEnd()>0.f);
		const auto& ScrollGeometry=ObjectiveScroll->GetCachedGeometry();
		const auto* QuestPanel=Hub->GetWidgetFromName(TEXT("HubObjectivePanel"));
		const auto& PanelGeometry=QuestPanel->GetCachedGeometry();
		TestTrue(TEXT("Quest viewport remains inside the home panel"),
			ScrollGeometry.GetAbsolutePosition().Y+ScrollGeometry.GetAbsoluteSize().Y
			<=PanelGeometry.GetAbsolutePosition().Y+PanelGeometry.GetAbsoluteSize().Y+1.f);
		ObjectiveScroll->ScrollToEnd();
		PDInventoryControlsTests::Capture(Scaled,*FString::Printf(TEXT("Hub-QuestScrollEnd-%dx%d.png"),Size.X,Size.Y),FVector2D(Size));
		TestTrue(TEXT("Last accepted quest can be reached"),ObjectiveScroll->GetScrollOffset()>0.f);
		ObjectiveScroll->ScrollToStart();
		const auto* HomeLabel=CastChecked<UTextBlock>(HomeTab->GetWidgetFromName(TEXT("Text_Label")));
		const float TextScale=HomeLabel->GetCachedGeometry().GetAccumulatedLayoutTransform().GetScale();
		for(const FName Name:{FName(TEXT("HubTradersButton"))})
		{
			const auto* Tab=CastChecked<UUserWidget>(Hub->GetWidgetFromName(Name));
			const auto* Label=CastChecked<UTextBlock>(Tab->GetWidgetFromName(TEXT("Text_Label")));
			TestTrue(TEXT("Top menu fonts remain identical after resolution changes"),Label->GetFont()==HomeLabel->GetFont());
			TestTrue(TEXT("Top menu labels share one effective DPI scale"),FMath::IsNearlyEqual(Label->GetCachedGeometry().GetAccumulatedLayoutTransform().GetScale(),TextScale,.001f));
		}
		Content->SetContent(SNullWidget::NullWidget);
		if(PreviousParent.IsValid())HubSlate->AssignParentWidget(PreviousParent);
	}
	*Runtime=OriginalProgress;Service->OnRuntimeChanged.Broadcast();

	auto* InventoryStack = UI->GetPrimaryLayout()->GetLayerStack(EPDUILayer::GameMenu);
	InventoryStack->SetTransitionDuration(0.f);
	auto* TrashTab = Cast<UPDButtonBase>(Hub->GetWidgetFromName(TEXT("HubTrashButton")));
	if (TestNotNull(TEXT("Trash tab is authored in the station hub"), TrashTab))
	{
		TrashTab->OnClicked().Broadcast();
		auto* TrashScreen = Cast<UPDInventoryScreenWidget>(InventoryStack->GetActiveWidget());
		if (TestNotNull(TEXT("Trash tab opens the inventory"), TrashScreen))
		{
			TestTrue(TEXT("The inventory shows the station trash"), TrashScreen->GetOpenedContainer() == State->GetStationTrash());
			auto* StorageButton=CastChecked<UPDButtonBase>(TrashScreen->GetWidgetFromName(TEXT("StationTrashButton")));
			const auto StorageVisibility=StorageButton->GetVisibility();StorageButton->SetVisibility(ESlateVisibility::Visible);
			TestTrue(TEXT("Storage hover keeps the quiet background without yellow fill"),StorageButton->GetStyle()->NormalHovered==StorageButton->GetStyle()->NormalBase);
			const auto StorageSlate=StorageButton->TakeWidget();
			const auto StorageInput=StorageButton->GetRootWidget()->TakeWidget()->GetChildren()->GetChildAt(0);
			StorageInput->OnMouseEnter(FGeometry(),FPointerEvent());
			StorageSlate->OnMouseEnter(FGeometry(),FPointerEvent());
			FWidgetPath StorageFocus; StorageFocus.Widgets.AddWidget(FArrangedWidget(StorageSlate,FGeometry()));
			StorageSlate->OnFocusChanging(FWeakWidgetPath(),StorageFocus,FFocusEvent(EFocusCause::Mouse,0));
			PDUIAccent::Paint(*StorageButton,TEXT("FX_Interaction"),1.f,0.f,1.f);
			PDInventoryControlsTests::Capture(TrashScreen->TakeWidget(),TEXT("Inventory-Trash-Hover.png"),FVector2D(1280,720));
			StorageInput->OnMouseLeave(FPointerEvent());
			StorageSlate->OnMouseLeave(FPointerEvent());
			auto* StorageFX=CastChecked<UImage>(StorageButton->GetWidgetFromName(TEXT("FX_Interaction")))->GetDynamicMaterial();
			if(TestNotNull(TEXT("The actual storage action uses its authored effect"),StorageFX))
				TestEqual(TEXT("Mouse focus cannot retain storage hover after leaving"),StorageFX->K2_GetScalarParameterValue(TEXT("Attention")),0.f);
			StorageSlate->OnFocusChanging(FWeakWidgetPath(StorageFocus),FWidgetPath(),FFocusEvent(EFocusCause::Cleared,0));
			PDUIAccent::Paint(*StorageButton,TEXT("FX_Interaction"),0.f,0.f,1.f);
			PDInventoryControlsTests::Capture(TrashScreen->TakeWidget(),TEXT("Inventory-Trash-Released.png"),FVector2D(1280,720));
			StorageButton->SetVisibility(StorageVisibility);
			TrashScreen->DeactivateWidget();
		}
	}
	const auto PressTab = [&](bool bRepeat)
	{
		return HubSlate->OnPreviewKeyDown(Hub->GetCachedGeometry(),
			FKeyEvent(EKeys::Tab, FModifierKeysState(), 0, bRepeat, 0, 0)).IsEventHandled();
	};
	const auto OpenAndCloseInventory = [&]
	{
		TestTrue(TEXT("Hub handles Tab"), PressTab(false));
		auto* Inventory = Cast<UPDInventoryScreenWidget>(InventoryStack->GetActiveWidget());
		if (!TestNotNull(TEXT("Tab opens the actual inventory on the menu stack"), Inventory)) return;
		TestTrue(TEXT("Held Tab is consumed without toggling again"), PressTab(true) && Inventory->IsActivated());
		const FKeyEvent Escape(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
		Inventory->TakeWidget()->OnKeyDown(Inventory->GetCachedGeometry(), Escape);
		TestTrue(TEXT("Esc closes inventory and keeps the hub active"), !Inventory->IsActivated() && Hub->IsActivated());
	};
	OpenAndCloseInventory();
	for (const FKey& Button : {EKeys::LeftMouseButton, EKeys::RightMouseButton})
	{
		const FPointerEvent Click(0, FVector2D::ZeroVector, FVector2D::ZeroVector, TSet<FKey>{Button}, Button, 0.f, FModifierKeysState());
		const FReply Reply = HubSlate->OnMouseButtonDown(Hub->GetCachedGeometry(), Click);
		TestTrue(FString::Printf(TEXT("Blank %s click targets hub focus"), *Button.GetFName().ToString()),
			Reply.IsEventHandled() && Reply.GetUserFocusRecepient() == HubSlate);
		OpenAndCloseInventory();
	}
	UI->RemoveWidget(Hub);
	Snapshot->Phase=EPDStationPhase::TravellingToRaid;
	State->OnStationStateChanged.Broadcast();
	TestFalse(TEXT("Opening rejected after camp starts traveling"),UI->OpenStationPreparation());
	UI->PlayerControllerChanged(nullptr);
	return true;
}
#endif
