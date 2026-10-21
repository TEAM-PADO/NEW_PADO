#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/PDStationPreparationDoor.h"
#include "UI/Station/PDStationChoiceButton.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "UI/Common/PDButtonBase.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Components/UniformGridPanel.h"
#include "Components/Border.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "UObject/UnrealType.h"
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
#include "Slate/SceneViewport.h"
#include "Widgets/SViewport.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"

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
	FPDStationRegionState CoreRegion; CoreRegion.Access.RegionId=TEXT("TestRegion"); CoreRegion.DisplayName=FText::FromString(TEXT("시험 지역"));
	CoreRegion.bIsAvailable=true; CoreRegion.Access.Code=EPDRegionAccessCode::ProfileNotReady;
	RegionSnapshot.Regions.Add(CoreRegion); RegionSnapshot.SelectedRegionId=CoreRegion.Access.RegionId;
	VM->RefreshRegions(RegionSnapshot);
	FPDStationMemberView Local; Local.PlayerState=Player; Local.bLocal=Local.bHost=true; Local.Name=FText::FromString(TEXT("나")); VM->Members.Add(Local);
	FPDStationMemberView Other; Other.PlayerState=Guest; Other.Name=FText::FromString(TEXT("동료")); Other.bReady=true; VM->Members.Add(Other);
	auto* Screen=CreateWidget<UPDStationPrepWidget>(World); Screen->ViewModel=VM;
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Screen,false);
	const auto Slate=Screen->TakeWidget(); Screen->Refresh();
	TestEqual(TEXT("Approved six-slot grid"),Screen->CharacterGrid->GetChildrenCount(),6);
	TestNotNull(TEXT("Portrait atlas is included"),Screen->PreparationAtlas.Get());
	TestNotNull(TEXT("Ability tooltip exists without a selection API"),Screen->CharacterCards[0]->GetToolTip());
	TestFalse(TEXT("Disconnected character selection cannot submit"),VM->RequestSelection(EPDStationSelectionKind::Character,TEXT("anything")));
	TestTrue(TEXT("Existing ready remains available"),Screen->ReadyButton->GetIsEnabled());
	Screen->OpenRegionPicker(); TestNotNull(TEXT("Host can browse region panel"),Screen->RegionPicker.Get());
	TestFalse(TEXT("Preview never fabricates selectable region IDs"),Screen->RegionCards[0]->GetIsEnabled());
	TestFalse(TEXT("Picker blocks underlying ready interaction"),Screen->MainPanel->GetIsEnabled());
	Screen->NativeOnHandleBackAction(); TestNull(TEXT("Back closes picker first"),Screen->RegionPicker.Get());
	TestTrue(TEXT("Picker close restores preparation input"),Screen->MainPanel->GetIsEnabled());
	FPDStationSelectionSnapshot Selection;
	Selection.Characters=Screen->CharacterOptions();
	for(int32 Index=0;Index<Selection.Characters.Num();++Index)Selection.Characters[Index].Id=FName(*FString::Printf(TEXT("TestCharacter%d"),Index));
	Selection.bCanSelectCharacter=true;
	FPDStationMemberSelection Pick; Pick.PlayerState=Player; Pick.CharacterId=Selection.Characters[0].Id; Selection.Members.Add(Pick);
	Pick.PlayerState=Guest; Pick.CharacterId=Selection.Characters[2].Id; Selection.Members.Add(Pick);
	TArray<FPDStationSelectionRequest> Requests;
	VM->OnNativeSelectionRequested.AddLambda([&Requests](const auto& Request){Requests.Add(Request);});
	TestTrue(TEXT("Adapter snapshot accepted in current camp"),VM->ApplySelectionSnapshot(World,Selection));
	TestFalse(TEXT("Duplicate/stale revision ignored"),VM->ApplySelectionSnapshot(World,Selection));
	TestEqual(TEXT("Guest character resolved by PlayerState identity"),VM->GetCharacterId(Guest),Selection.Characters[2].Id);
	Screen->CharacterCards[1]->OnClicked().Broadcast();
	TestEqual(TEXT("Card forwards one real option ID"),Requests.Num(),1);
	TestTrue(TEXT("Second selection blocked while pending"),VM->IsSelectionPending()&&!VM->RequestSelection(EPDStationSelectionKind::Character,Selection.Characters[3].Id));
	TestEqual(TEXT("No optimistic character change"),VM->GetCharacterId(Player),Selection.Characters[0].Id);
	TestFalse(TEXT("Pending selection blocks ready/start"),Screen->ReadyButton->GetIsEnabled());
	TestFalse(TEXT("Old response cannot release new request"),VM->CompleteSelectionRequest(FGuid::NewGuid(),true,FText::GetEmpty()));
	VM->CompleteSelectionRequest(Requests.Last().RequestId,false,FText::FromString(TEXT("선택 거절")));
	TestEqual(TEXT("Failure keeps confirmed character"),VM->GetCharacterId(Player),Selection.Characters[0].Id);
	Screen->CharacterCards[1]->OnClicked().Broadcast();
	VM->CompleteSelectionRequest(Requests.Last().RequestId,true,FText::GetEmpty());
	TestEqual(TEXT("Success acknowledgement alone never changes selection"),VM->GetCharacterId(Player),Selection.Characters[0].Id);
	Selection.Revision++; Selection.Members[0].CharacterId=Selection.Characters[1].Id;
	VM->ApplySelectionSnapshot(World,Selection);
	TestEqual(TEXT("Confirmed snapshot updates character"),VM->GetCharacterId(Player),Selection.Characters[1].Id);
	VM->bLocalReady=true; Screen->Refresh();
	TestFalse(TEXT("Ready locks character choice"),VM->CanSelectCharacter());
	VM->bLocalReady=false; Screen->Refresh(); TestTrue(TEXT("Unready permits character choice"),VM->CanSelectCharacter());
	VM->bLocalHost=false; Screen->Refresh(); Screen->OpenRegionPicker();
	TestNotNull(TEXT("Guest can inspect the replicated region list"),Screen->RegionPicker.Get());
	TestFalse(TEXT("Guest has no active selection buttons"),Screen->RegionCards[0]->GetIsEnabled());
	Screen->CloseRegionPicker();
	TestFalse(TEXT("Guest cannot submit region selection"),VM->RequestSelection(EPDStationSelectionKind::Region,TEXT("TestRegion")));
	VM->bLocalHost=true;
	TestFalse(TEXT("Unavailable region is rejected"),VM->RequestSelection(EPDStationSelectionKind::Region,TEXT("TestRegion")));
	Screen->Refresh();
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
	TestEqual(TEXT("Reopening reads current confirmed snapshot"),Reopened->CharacterOptions()[1].Id,VM->GetCharacterId(Player));
	VM->RequestSelection(EPDStationSelectionKind::Character,Selection.Characters[0].Id); const FGuid BeforeTravel=Requests.Last().RequestId;
	VM->Unbind();
	TestTrue(TEXT("Travel resets selection and pending state"),VM->GetCharacterId(Player).IsNone()&&!VM->IsSelectionPending());
	TestFalse(TEXT("Response from previous world ignored"),VM->CompleteSelectionRequest(BeforeTravel,true,FText::GetEmpty()));
	TestFalse(TEXT("Old camp snapshot ignored after unbind"),VM->ApplySelectionSnapshot(World,Selection));
	Reopened->ViewModel=nullptr;
	// Real common interaction checks: range, membership, ready cancellation access and phase.
	auto* Pawn=PDCharacterTestUtils::SpawnPlayerCharacter(World);
	auto* Controller=World->SpawnActor<APDPlayerController>(); Controller->PlayerState=Pawn->GetPlayerState(); Controller->Possess(Pawn);
	auto* Snapshot=FindFProperty<FStructProperty>(APDStationGameState::StaticClass(),TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(State);
	Snapshot->Participants.AddDefaulted_GetRef().PlayerState=Controller->PlayerState;
	auto* Door=World->SpawnActor<APDStationPreparationDoor>(FVector(0,120,0),FRotator::ZeroRotator);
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
	TSharedPtr<FSceneViewport> Scene=MakeShared<FSceneViewport>(Viewport,SNew(SViewport)); Viewport->Viewport=Scene.Get();
	ON_SCOPE_EXIT {Instance->Shutdown(); Viewport->Viewport=nullptr; Scene.Reset(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); Instance->RemoveFromRoot();};
	FString Error; ULocalPlayer* Player=Instance->CreateLocalPlayer(0,Error,false);
	if(!TestNotNull(TEXT("Local player"),Player))return false;
	World->InitializeActorsForPlay(FURL());
	auto* Pawn=PDCharacterTestUtils::SpawnPlayerCharacter(World);
	auto* Controller=World->SpawnActor<APDPlayerController>();
	Controller->Player=Player; Player->PlayerController=Controller; Controller->SetAsLocalPlayerController();
	Controller->PlayerState=Pawn->GetPlayerState(); Controller->Possess(Pawn);
	auto* State=World->SpawnActor<APDStationGameState>(); World->SetGameState(State);
	auto* Snapshot=FindFProperty<FStructProperty>(APDStationGameState::StaticClass(),TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(State);
	auto& Member=Snapshot->Participants.AddDefaulted_GetRef(); Member.PlayerState=Controller->PlayerState; Member.bHost=true;
	auto* UI=Player->GetSubsystem<UPDUISubsystem>(); UI->PlayerControllerChanged(Controller);
	if(!TestNotNull(TEXT("Real primary layout"),UI->GetPrimaryLayout()))return false;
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
	Snapshot->Phase=EPDStationPhase::TravellingToRaid;
	TestFalse(TEXT("Opening rejected after camp starts traveling"),UI->OpenStationPreparation());
	UI->PlayerControllerChanged(nullptr);
	return true;
}
#endif
