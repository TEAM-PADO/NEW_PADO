#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/PDStationPreparationView.h"
#include "UI/Station/PDStationPreparationDoor.h"
#include "UI/Station/PDStationChoiceButton.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "Blueprint/WidgetTree.h"
#include "UI/Common/PDButtonBase.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/Button.h"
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
#include "Slate/SceneViewport.h"
#include "Widgets/SViewport.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "EnhancedPlayerInput.h"
#include "EnhancedInputComponent.h"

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
	const auto Capture=[&](FVector2D Size,const TCHAR* File)
	{
		if(!FApp::CanEverRender())return;
		FWidgetRenderer Renderer(false); Renderer.DrawWidget(Slate,Size);
		if(auto* Target=Renderer.DrawWidget(Slate,Size))
		{
			FBufferArchive Bytes; IFileManager::Get().MakeDirectory(*(FPaths::ProjectSavedDir()/TEXT("StationPreparation")),true);
			if(FImageUtils::ExportRenderTarget2DAsPNG(Target,Bytes))FFileHelper::SaveArrayToFile(Bytes,*(FPaths::ProjectSavedDir()/TEXT("StationPreparation")/File));
		}
	};
	Capture(FVector2D(1600,900),TEXT("Preparation-900p.png")); Capture(FVector2D(1280,720),TEXT("Preparation-720p.png"));
	Screen->OpenRegionPicker(); Capture(FVector2D(1600,900),TEXT("RegionPicker-900p.png")); Screen->CloseRegionPicker();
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
	Snapshot->Phase=EPDStationPhase::TravellingToRaid;
	State->OnStationStateChanged.Broadcast();
	TestFalse(TEXT("Opening rejected after camp starts traveling"),UI->OpenStationPreparation());
	UI->PlayerControllerChanged(nullptr);
	return true;
}
#endif
