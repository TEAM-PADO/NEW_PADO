#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Station/PDStationGameMode.h"
#include "Core/Station/PDStationGameState.h"
#include "Character/PDPlayerController.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "Tests/PDTestWorldUtils.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/PDStationChoiceButton.h"
#include "Components/Border.h"
#include "Components/ScrollBox.h"
#include "GameFramework/PlayerState.h"
#include "UObject/UnrealType.h"
#include "ICommonInputModule.h"
#include "CommonInputSettings.h"
#include "Slate/WidgetRenderer.h"
#include "ImageUtils.h"
#include "Serialization/BufferArchive.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "HAL/FileManager.h"

namespace
{
bool RestoreRegionUITestProgress(APDPlayerController* Controller)
{
	auto* Services=Controller->FindComponentByClass<UPDServiceComponent>();
	auto* Quests=NewObject<UDataTable>(Services); Quests->RowStruct=FPDServiceQuestData::StaticStruct();
	FPDServiceQuestData Quest; Quest.UnlockRegions={TEXT("Test_UI_Locked")}; Quests->AddRow(TEXT("TestQuest"),Quest);
	auto* Research=NewObject<UDataTable>(Services); Research->RowStruct=FPDServiceResearchData::StaticStruct();
	FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(),TEXT("ServiceQuests"))->SetPropertyValue_InContainer(Services,FSoftObjectPtr(Quests));
	FindFProperty<FSoftObjectProperty>(UPDServiceComponent::StaticClass(),TEXT("ServiceResearch"))->SetPropertyValue_InContainer(Services,FSoftObjectPtr(Research));
	Services->OnProgressCommitted.AddLambda([](const FPDServiceCommittedSnapshot&){});
	FPDServicePersistenceContext Context; Context.SessionId=FGuid::NewGuid(); Context.ProfileId=FGuid::NewGuid(); Context.RestoreGenerationId=FGuid::NewGuid();
	Context.RequestContextId=Services->BeginProgressRestore(Context).RequestContextId;
	const auto Prepared=Services->PrepareProgressRestore(Context,FPDServiceProgressData());
	if(Prepared.Code!=EPDServiceRestoreCode::Success)return false;
	const auto Applied=Services->ApplyPreparedProgressRestore(Context,Prepared.PreparationId).Code;
	return (Applied==EPDServiceRestoreCode::Success || Applied==EPDServiceRestoreCode::NoChange)
		&& Services->CompleteProgressRestore(Context,Prepared.PreparationId).Code==EPDServiceRestoreCode::Success;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationRegionUITest,"PADO.UI.Station.CoreRegionBridge",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDStationRegionUITest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Settings=GetMutableDefault<UPDGameFlowSettings>(); const auto Previous=Settings->Regions; const FName PreviousDefault=Settings->DefaultRegionId;
	FWorldContext* Context=nullptr; UWorld* World=PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if(!TestNotNull(TEXT("World"),World))return false;
	auto* HostVM=NewObject<UPDStationViewModel>(); auto* GuestVM=NewObject<UPDStationViewModel>(); HostVM->AddToRoot(); GuestVM->AddToRoot();
	ON_SCOPE_EXIT {HostVM->DeinitializeViewModel(); GuestVM->DeinitializeViewModel(); HostVM->RemoveFromRoot(); GuestVM->RemoveFromRoot(); PDTestWorldUtils::DestroyTestWorld(World); Settings->Regions=Previous; Settings->DefaultRegionId=PreviousDefault;};
	FPDRegionDefinition First; First.RegionId=TEXT("Test_UI_First"); First.DisplayName=FText::FromString(TEXT("첫 지역")); First.Level=TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Engine/Maps/Entry.Entry"))); First.bDefaultUnlocked=First.bIsAvailable=true;
	auto Second=First; Second.RegionId=TEXT("Test_UI_Second"); Second.DisplayName=FText::FromString(TEXT("두 번째 지역"));
	auto Locked=First; Locked.RegionId=TEXT("Test_UI_Locked"); Locked.bDefaultUnlocked=false;
	auto Future=First; Future.RegionId=TEXT("Test_UI_Future"); Future.bIsAvailable=false; Future.Level.Reset();
	Settings->Regions={First,Second,Locked,Future}; Settings->DefaultRegionId=First.RegionId;
	auto* Mode=World->SpawnActor<APDStationGameMode>(); auto* State=World->SpawnActor<APDStationGameState>(); World->SetGameState(State); Mode->GameState=State;
	FindFProperty<FObjectPropertyBase>(UWorld::StaticClass(),TEXT("AuthorityGameMode"))->SetObjectPropertyValue_InContainer(World,Mode);
	auto* Host=World->SpawnActor<APDPlayerController>(); auto* Guest=World->SpawnActor<APDPlayerController>(); Mode->HostController=Host;
	for(auto* Controller:{Host,Guest})
	{
		Controller->SetAsLocalPlayerController(); Controller->PlayerState=World->SpawnActor<APlayerState>(); Controller->PlayerState->SetOwner(Controller);
		Controller->PlayerState->SetPlayerName(Controller==Host?TEXT("방장"):TEXT("동료")); Mode->RegisterStationParticipant(Controller);
		TestTrue(TEXT("Real NPC progress restore"),RestoreRegionUITestProgress(Controller));
		FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(),TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(Controller,true);
	}
	Mode->RefreshRegionAccess();
	for(auto* VM:{HostVM,GuestVM})
	{
		VM->StationState=State; VM->BoundController=VM==HostVM?Host:Guest;
		VM->BoundController->OnStationRegionResult.AddUniqueDynamic(VM,&UPDStationViewModel::HandleRegionResult);
		VM->BoundController->OnStationRequestResult.AddUniqueDynamic(VM,&UPDStationViewModel::HandleRequestResult);
		State->OnStationStateChanged.AddUniqueDynamic(VM,&UPDStationViewModel::HandleStationStateChanged); VM->Refresh();
	}
	TestEqual(TEXT("Host and guest read same core list"),GuestVM->GetRegions().Num(),4);
	TestEqual(TEXT("Initial confirmed region"),HostVM->GetSelectedRegionId(),First.RegionId);
	TestTrue(TEXT("Host-only selection controls"),HostVM->CanSelectRegion()&&!GuestVM->CanSelectRegion());
	TestFalse(TEXT("Locked cannot submit"),HostVM->RequestSelection(EPDStationSelectionKind::Region,Locked.RegionId));
	TestTrue(TEXT("Locked player name shown"),HostVM->GetRegions()[2].UnavailableReason.ToString().Contains(TEXT("동료")));
	TestTrue(TEXT("Unlock and content availability remain distinct"),HostVM->GetRegions()[3].bAllPlayersUnlocked&&!HostVM->GetRegions()[3].bContentAvailable&&!HostVM->GetRegions()[3].bAvailable);
	TestEqual(TEXT("Unlocked but not provided text"),HostVM->GetRegions()[3].UnavailableReason.ToString(),UPDStationViewModel::Text(TEXT("Station.Region.UnlockedComingSoon")).ToString());
	auto* Screen=CreateWidget<UPDStationPrepWidget>(World); Screen->ViewModel=HostVM;
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Screen,false);
	const auto Slate=Screen->TakeWidget(); Screen->Refresh(); Screen->OpenRegionPicker();
	const auto Capture=[&](const TCHAR* File)
	{
		if(!FApp::CanEverRender())return;
		FWidgetRenderer Renderer(false); Renderer.DrawWidget(Slate,FVector2D(1600,900));
		if(auto* Target=Renderer.DrawWidget(Slate,FVector2D(1600,900)))
		{
			FBufferArchive Bytes; IFileManager::Get().MakeDirectory(*(FPaths::ProjectSavedDir()/TEXT("StationRegionLink")),true);
			if(FImageUtils::ExportRenderTarget2DAsPNG(Target,Bytes))FFileHelper::SaveArrayToFile(Bytes,*(FPaths::ProjectSavedDir()/TEXT("StationRegionLink")/File));
		}
	};
	if(!TestEqual(TEXT("Picker contains replicated regions"),Screen->RegionCards.Num(),4))return false;
	TestTrue(TEXT("Allowed host choice enabled"),Screen->RegionCards[1]->GetIsEnabled());
	TestFalse(TEXT("Unavailable choice disabled"),Screen->RegionCards[3]->GetIsEnabled());
	Capture(TEXT("HostRegionPicker.png"));
	if(auto* Scroll=Cast<UScrollBox>(Screen->RegionCards[0]->GetParent()->GetParent()->GetParent()))
	{
		Scroll->ScrollToEnd(); Capture(TEXT("RegionAccessReasons.png"));
	}
	FString Error; Mode->TrySetPlayerReady(Host,true,Error); Mode->TrySetPlayerReady(Guest,true,Error);
	Screen->RegionCards[1]->OnClicked().Broadcast();
	TestEqual(TEXT("UI card calls actual Controller/server API"),State->GetStationSnapshot().SelectedRegionId,Second.RegionId);
	TestEqual(TEXT("Guest sees confirmed region"),GuestVM->GetSelectedRegionId(),Second.RegionId);
	TestFalse(TEXT("Real region change resets all ready"),HostVM->IsLocalReady()||GuestVM->IsLocalReady());
	TestFalse(TEXT("Coded response releases selection pending"),HostVM->IsSelectionPending());
	Screen->OpenRegionPicker(); Screen->CloseRegionPicker();
	TestEqual(TEXT("Reopening retains server-confirmed region"),Screen->RegionOptions()[1].Id,HostVM->GetSelectedRegionId());
	Mode->TrySetPlayerReady(Host,true,Error); Mode->TrySetPlayerReady(Guest,true,Error);
	HostVM->RequestSelection(EPDStationSelectionKind::Region,Second.RegionId);
	TestTrue(TEXT("Same region keeps server readiness"),State->AreAllPlayersReady());
	// A stale allowed UI row is revalidated by the server; generic compatibility response must not overwrite Code text.
	Settings->Regions[0].bIsAvailable=false;
	HostVM->RequestSelection(EPDStationSelectionKind::Region,First.RegionId);
	TestEqual(TEXT("Rejected selection preserves confirmed region"),HostVM->GetSelectedRegionId(),Second.RegionId);
	TestEqual(TEXT("Code-based failure survives generic event"),HostVM->GetNoticeText().ToString(),UPDStationViewModel::Text(TEXT("Station.Region.UnlockedComingSoon")).ToString());
	FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(),TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(Guest,false); Mode->RefreshRegionAccess();
	TestTrue(TEXT("Restore-incomplete party member named"),HostVM->GetRegions()[1].UnavailableReason.ToString().Contains(TEXT("동료")));
	TestFalse(TEXT("Ready reset mirrored after access loss"),HostVM->IsLocalReady()||GuestVM->IsLocalReady());
	TestFalse(TEXT("Restore-incomplete region cannot submit"),HostVM->RequestSelection(EPDStationSelectionKind::Region,Second.RegionId));
	Screen->ViewModel=GuestVM; Screen->Refresh(); Screen->OpenRegionPicker();
	TestNotNull(TEXT("Guest can inspect list"),Screen->RegionPicker.Get());
	for(const auto& Card:Screen->RegionCards)TestFalse(TEXT("Guest choices disabled"),Card->GetIsEnabled());
	Capture(TEXT("GuestRegionPicker.png"));
	Screen->CloseRegionPicker(); Screen->ViewModel=nullptr;
	HostVM->Unbind(); GuestVM->Unbind();
	TestTrue(TEXT("World change clears region presentation"),HostVM->GetRegions().IsEmpty()&&HostVM->GetSelectedRegionId().IsNone());
	return true;
}
#endif
