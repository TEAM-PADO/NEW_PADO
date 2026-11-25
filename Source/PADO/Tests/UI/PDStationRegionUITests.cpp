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
#include "UI/Station/PDStationHUDWidget.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Blueprint/WidgetTree.h"
#include "Components/ScrollBox.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "CommonTextBlock.h"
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
#include "Engine/GameInstance.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "Tests/UI/PDStationDepartureTestReceiver.h"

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
	auto* Instance=NewObject<UGameInstance>(GEngine); Instance->AddToRoot(); Instance->InitializeStandalone();
	UWorld* World=Instance->GetWorld(); World->InitializeActorsForPlay(FURL());
	if(!TestNotNull(TEXT("World"),World))return false;
	auto* HostVM=NewObject<UPDStationViewModel>(); auto* GuestVM=NewObject<UPDStationViewModel>(); HostVM->AddToRoot(); GuestVM->AddToRoot();
	ON_SCOPE_EXIT {HostVM->DeinitializeViewModel(); GuestVM->DeinitializeViewModel(); HostVM->RemoveFromRoot(); GuestVM->RemoveFromRoot(); World->EndPlay(EEndPlayReason::Quit); Instance->Shutdown(); PDTestWorldUtils::DestroyTestWorld(World); Instance->RemoveFromRoot(); Settings->Regions=Previous; Settings->DefaultRegionId=PreviousDefault;};
	FPDRegionDefinition First; First.RegionId=TEXT("CityHall"); First.DisplayName=FText::FromString(TEXT("폐허 도시의 시청")); First.Level=TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Engine/Maps/Entry.Entry"))); First.bDefaultUnlocked=First.bIsAvailable=true;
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
	auto* HostHUD=CreateWidget<UPDStationHUDWidget>(World); HostHUD->ViewModel=HostVM;
	auto* GuestHUD=CreateWidget<UPDStationHUDWidget>(World); GuestHUD->ViewModel=GuestVM;
	const auto HostHUDSlate=HostHUD->TakeWidget(); const auto GuestHUDSlate=GuestHUD->TakeWidget();
	TestEqual(TEXT("Host HUD shows confirmed map name"),HostHUD->RegionNameText->GetText().ToString(),First.DisplayName.ToString());
	TestEqual(TEXT("Guest HUD shows the same confirmed map name"),GuestHUD->RegionNameText->GetText().ToString(),First.DisplayName.ToString());
	TestNotNull(TEXT("Guest sees the CityHall thumbnail without opening the door"),GuestHUD->RegionImage->GetBrush().GetResourceObject());
	TestTrue(TEXT("Host and guest resolve the same thumbnail"),HostHUD->RegionImage->GetBrush().GetResourceObject()==GuestHUD->RegionImage->GetBrush().GetResourceObject());
	TestEqual(TEXT("HUD lists all participants"),GuestHUD->MemberList->GetChildrenCount(),2);
	TestTrue(TEXT("Guest HUD explains direct P ready"),GuestHUD->ReadyHintText->GetText().ToString().Contains(TEXT("[P]")));
	TestFalse(TEXT("Host HUD directs to the door rather than P"),HostHUD->ReadyHintText->GetText().ToString().Contains(TEXT("[P]")));
	const auto CaptureHUD=[&](const TSharedRef<SWidget>& Widget,FVector2D Size,const TCHAR* File)
	{
		if(!FApp::CanEverRender())return;
		FWidgetRenderer Renderer(false); Renderer.DrawWidget(Widget,Size);
		if(auto* Target=Renderer.DrawWidget(Widget,Size))
		{
			FBufferArchive Bytes; IFileManager::Get().MakeDirectory(*(FPaths::ProjectSavedDir()/TEXT("CampHUD")),true);
			if(FImageUtils::ExportRenderTarget2DAsPNG(Target,Bytes)) FFileHelper::SaveArrayToFile(Bytes,*(FPaths::ProjectSavedDir()/TEXT("CampHUD")/File));
		}
	};
	CaptureHUD(HostHUDSlate,FVector2D(1600,900),TEXT("Host-900p.png"));
	CaptureHUD(GuestHUDSlate,FVector2D(1280,720),TEXT("Guest-720p.png"));
	// 배치 확인용 4인 표시는 UI 자료만 복사한다. 실제 서버 참가자·준비 상태는 바꾸지 않는다.
	const auto PreviousHUDMembers=GuestVM->Members;
	for(int32 Index=0;Index<2;++Index)
	{
		FPDStationMemberView Member; Member.Name=FText::FromString(Index==0?TEXT("세 번째 팀원"):TEXT("네 번째 팀원")); Member.bReady=Index==0;
		GuestVM->Members.Add(Member);
	}
	GuestHUD->Refresh();
	CaptureHUD(GuestHUDSlate,FVector2D(1280,720),TEXT("Guest-FourMembers-720p.png"));
	GuestVM->Members=PreviousHUDMembers; GuestHUD->Refresh();
	TestTrue(TEXT("Host-only selection controls"),HostVM->CanSelectRegion()&&!GuestVM->CanSelectRegion());
	TestFalse(TEXT("Locked cannot submit"),HostVM->RequestSelection(EPDStationSelectionKind::Region,Locked.RegionId));
	TestTrue(TEXT("Locked player name shown"),HostVM->GetRegions()[2].UnavailableReason.ToString().Contains(TEXT("동료")));
	TestTrue(TEXT("Unlock and content availability remain distinct"),HostVM->GetRegions()[3].bAllPlayersUnlocked&&!HostVM->GetRegions()[3].bContentAvailable&&!HostVM->GetRegions()[3].bAvailable);
	TestEqual(TEXT("Unlocked but not provided text"),HostVM->GetRegions()[3].UnavailableReason.ToString(),UPDStationViewModel::Text(TEXT("Station.Region.UnlockedComingSoon")).ToString());
	auto* Screen=CreateWidget<UPDStationPrepWidget>(World); Screen->ViewModel=HostVM;
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Screen,false);
	const auto Slate=Screen->TakeWidget(); Screen->Refresh();
	auto* MapInput=Cast<UButton>(Screen->MapButton->WidgetTree->RootWidget);
	if(!TestNotNull(TEXT("Map card exposes its CommonUI input button"),MapInput))return false;
	MapInput->OnClicked.Broadcast();
	if(!TestNotNull(TEXT("Map input opens the core region list"),Screen->RegionPicker.Get()))return false;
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
	auto* RegionInput=Cast<UButton>(Screen->RegionCards[1]->WidgetTree->RootWidget);
	if(!TestNotNull(TEXT("Region card exposes its CommonUI input button"),RegionInput))return false;
	RegionInput->OnClicked.Broadcast();
	TestNull(TEXT("Successful region input closes picker"),Screen->RegionPicker.Get());
	TestEqual(TEXT("UI card calls actual Controller/server API"),State->GetStationSnapshot().SelectedRegionId,Second.RegionId);
	TestEqual(TEXT("Guest sees confirmed region"),GuestVM->GetSelectedRegionId(),Second.RegionId);
	TestEqual(TEXT("Server region change refreshes host HUD"),HostHUD->RegionNameText->GetText().ToString(),Second.DisplayName.ToString());
	TestEqual(TEXT("Server region change refreshes guest HUD"),GuestHUD->RegionNameText->GetText().ToString(),Second.DisplayName.ToString());
	TestNull(TEXT("Missing thumbnail clears previous map image"),GuestHUD->RegionImage->GetBrush().GetResourceObject());
	TestTrue(TEXT("Missing thumbnail never shows a white block"),GuestHUD->RegionImageSize->GetVisibility()==ESlateVisibility::Collapsed);
	TestFalse(TEXT("Real region change resets all ready"),HostVM->IsLocalReady()||GuestVM->IsLocalReady());
	TestFalse(TEXT("Coded response releases selection pending"),HostVM->IsSelectionPending());
	const auto HubClass = LoadClass<UPDStationHUDWidget>(nullptr, TEXT("/Game/PADO/UI/Station/WBP_StationHub.WBP_StationHub_C"));
	auto* HostHub = HubClass ? CreateWidget<UPDStationHUDWidget>(World, HubClass) : nullptr;
	auto* GuestHub = HubClass ? CreateWidget<UPDStationHUDWidget>(World, HubClass) : nullptr;
	if (!TestNotNull(TEXT("Station home class"), HostHub) || !TestNotNull(TEXT("Guest station home"), GuestHub)) return false;
	const auto HostHubSlate = HostHub->TakeWidget();
	const auto GuestHubSlate = GuestHub->TakeWidget();
	HostHub->ViewModel = HostVM;
	GuestHub->ViewModel = GuestVM;
	HostHub->RefreshMenuDestinations();
	GuestHub->RefreshMenuDestinations();
	auto* HostList = PDUIAuthored::Find<UVerticalBox>(*HostHub, TEXT("HubDestinationList"));
	auto* GuestList = PDUIAuthored::Find<UVerticalBox>(*GuestHub, TEXT("HubDestinationList"));
	if (!TestNotNull(TEXT("Home destination list"), HostList) || !TestNotNull(TEXT("Guest destination list"), GuestList)) return false;
	TestEqual(TEXT("Home list includes locked released maps and omits unreleased maps"), HostList->GetChildrenCount(), 3);
	const auto HomeChoice = [](UVerticalBox& List, int32 Index)
	{
		auto* Row = List.GetChildAt(Index);
		return Row ? Cast<UPDButtonBase>(PDUIAuthored::FindDescendant(*Row, TEXT("HubDestinationButton"))) : nullptr;
	};
	auto* FirstHomeChoice = HomeChoice(*HostList, 0);
	auto* GuestHomeChoice = HomeChoice(*GuestList, 0);
	if (!TestNotNull(TEXT("Host can see a destination control"), FirstHomeChoice) || !TestNotNull(TEXT("Guest can inspect destination controls"), GuestHomeChoice)) return false;
	TestTrue(TEXT("Guest destinations are read-only"), GuestHomeChoice->GetLocked());
	GuestHomeChoice->OnClicked().Broadcast();
	TestEqual(TEXT("Guest home click cannot change the destination"), HostVM->GetSelectedRegionId(), Second.RegionId);
	Mode->TrySetPlayerReady(Guest, true, Error);
	HostHub->RefreshMenuDestinations();
	TestTrue(TEXT("Home warns before changing a ready party's destination"), HostHub->GetWidgetFromName(TEXT("HubDestinationHint"))->IsVisible());
	FirstHomeChoice->OnClicked().Broadcast();
	TestEqual(TEXT("Host home selection makes a server-confirmed change"), GuestVM->GetSelectedRegionId(), First.RegionId);
	TestFalse(TEXT("Home selection clears a guest's ready state"), GuestVM->IsLocalReady());
	HostVM->RequestSelection(EPDStationSelectionKind::Region, Second.RegionId);
	HostHub->ViewModel = nullptr;
	GuestHub->ViewModel = nullptr;
	Screen->OpenRegionPicker(); Screen->CloseRegionPicker();
	TestEqual(TEXT("Reopening retains server-confirmed region"),Screen->RegionOptions()[1].Id,HostVM->GetSelectedRegionId());
	Mode->TrySetPlayerReady(Host,true,Error); Mode->TrySetPlayerReady(Guest,true,Error);
	TestEqual(TEXT("Guest HUD changes P hint after ready"),GuestHUD->ReadyHintText->GetText().ToString(),UPDStationViewModel::Text(TEXT("Station.Hint.Unready")).ToString());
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
	Screen->CloseRegionPicker();
	TestFalse(TEXT("Restore-incomplete party blocks departure before requesting ready"),HostVM->CanRequestHostDeparture());
	FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(),TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(Guest,true);
	Settings->Regions[0].bIsAvailable=true; Mode->RefreshRegionAccess();
	auto* Receiver=NewObject<UPDStationDepartureTestReceiver>(Instance); Receiver->Mode=Mode;
	// 서버 승인까지 실제 경로를 사용한다. 이동 수신부만 시험용으로 대체해 월드를 유지한다.
	Mode->OnRaidStartApproved.Clear();
	Mode->OnRaidStartApproved.AddDynamic(Receiver,&UPDStationDepartureTestReceiver::HandleApproved);
	Host->OnStationRequestResult.AddDynamic(Receiver,&UPDStationDepartureTestReceiver::HandleResult);
	Screen->ViewModel=HostVM; Screen->Refresh();
	Screen->ReadyButton->OnClicked().Broadcast();
	TestTrue(TEXT("Host departure sets actual server ready"),HostVM->IsLocalReady()&&State->GetStationSnapshot().Participants[0].bReady);
	TestTrue(TEXT("Host waits for the guest"),HostVM->IsDepartureWaiting());
	HostVM->RequestHostDeparture();
	HostVM->RequestToggleReady();
	TestFalse(TEXT("Host cancellation clears departure intent and ready"),HostVM->IsDepartureWaiting()||HostVM->IsLocalReady());
	HostVM->RequestHostDeparture();
	HostVM->RequestSelection(EPDStationSelectionKind::Region,First.RegionId);
	TestFalse(TEXT("Region change cancels departure wait"),HostVM->IsDepartureWaiting());
	HostVM->RequestHostDeparture();
	auto* MutableSnapshot=FindFProperty<FStructProperty>(APDStationGameState::StaticClass(),TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(State);
	const auto OriginalPlayers=MutableSnapshot->Participants;
	MutableSnapshot->Participants.AddDefaulted(); State->OnStationStateChanged.Broadcast();
	TestFalse(TEXT("Roster change cancels departure wait"),HostVM->IsDepartureWaiting());
	MutableSnapshot->Participants=OriginalPlayers; State->OnStationStateChanged.Broadcast();
	Mode->TrySetPlayerReady(Host,false,Error);
	HostVM->RequestHostDeparture(); HostVM->Unbind();
	TestFalse(TEXT("World/controller unbind cancels queued departure"),HostVM->IsDepartureWaiting());
	HostVM->StationState=State; HostVM->BoundController=Host;
	Host->OnStationRegionResult.AddUniqueDynamic(HostVM,&UPDStationViewModel::HandleRegionResult);
	Host->OnStationRequestResult.AddUniqueDynamic(HostVM,&UPDStationViewModel::HandleRequestResult);
	State->OnStationStateChanged.AddUniqueDynamic(HostVM,&UPDStationViewModel::HandleStationStateChanged); HostVM->Refresh();
	// 이동 검증 실패는 안내 후 멈추고 자동 재요청하지 않는다.
	Mode->bUseSeamlessTravel=false;
	HostVM->RequestHostDeparture(); GuestVM->RequestToggleReady();
	PDTestWorldUtils::AdvanceTimers(*World,.05f);
	TestFalse(TEXT("Server rejection ends departure intent"),HostVM->IsDepartureWaiting()||HostVM->IsRequestPending());
	TestFalse(TEXT("Travel rejection is visible without an open window"),HostVM->GetNoticeText().IsEmpty());
	TestEqual(TEXT("Rejected request never approves travel"),Receiver->ApprovedStarts,0);
	TestEqual(TEXT("Server rejection is requested once"),Receiver->StartResults,1);
	Mode->bUseSeamlessTravel=true; Mode->TrySetPlayerReady(Guest,false,Error);
	HostVM->RequestSelection(EPDStationSelectionKind::Region,Second.RegionId);
	HostVM->RequestSelection(EPDStationSelectionKind::Region,First.RegionId);
	Screen->ViewModel=HostVM; Screen->Refresh(); Capture(TEXT("DepartureHost.png"));
	Screen->Refresh(); Screen->ReadyButton->OnClicked().Broadcast(); Screen->ViewModel=nullptr;
	TestTrue(TEXT("Closing the door window preserves explicit departure intent"),HostVM->IsDepartureWaiting());
	GuestVM->RequestToggleReady(); GuestVM->RequestToggleReady();
	PDTestWorldUtils::AdvanceTimers(*World,.05f);
	TestEqual(TEXT("Guest cancellation before dispatch prevents departure"),Receiver->ApprovedStarts,0);
	TestTrue(TEXT("Host continues waiting after a guest cancels ready"),HostVM->IsDepartureWaiting());
	GuestVM->RequestToggleReady(); PDTestWorldUtils::AdvanceTimers(*World,.05f);
	TestEqual(TEXT("Last guest ready uses actual server departure approval once"),Receiver->ApprovedStarts,1);
	TestTrue(TEXT("Server enters the existing travel phase"),State->GetStationSnapshot().Phase==EPDStationPhase::TravellingToRaid);
	PDTestWorldUtils::AdvanceTimers(*World,.05f);
	TestEqual(TEXT("Repeated state/timer updates do not send another departure"),Receiver->ApprovedStarts,1);
	TestEqual(TEXT("No automatic retry after approval"),Receiver->StartResults,2);
	Mode->RestoreAfterTravelFailure();
	Mode->TrySetPlayerReady(Host,false,Error); Mode->TrySetPlayerReady(Guest,false,Error);
	GuestVM->RequestToggleReady(); HostVM->RequestHostDeparture(); PDTestWorldUtils::AdvanceTimers(*World,.05f);
	TestEqual(TEXT("Host last: one click readies host and approves departure"),Receiver->ApprovedStarts,2);
	Mode->RestoreAfterTravelFailure(); Mode->TrySetPlayerReady(Host,false,Error);
	const auto* GuestState=Guest->PlayerState.Get(); Guest->Destroy();
	MutableSnapshot->Participants.RemoveAll([GuestState](const auto& Entry){return Entry.PlayerState==GuestState;});
	State->OnStationStateChanged.Broadcast(); Mode->RefreshRegionAccess();
	HostVM->RequestHostDeparture(); PDTestWorldUtils::AdvanceTimers(*World,.05f);
	TestEqual(TEXT("Solo departure needs no extra ready button"),Receiver->ApprovedStarts,3);
	HostVM->Unbind(); GuestVM->Unbind();
	HostHUD->Refresh(); GuestHUD->Refresh();
	TestEqual(TEXT("World change removes the previous map name"),GuestHUD->RegionNameText->GetText().ToString(),UPDStationViewModel::Text(TEXT("Station.Region.Waiting")).ToString());
	TestNull(TEXT("World change removes the previous thumbnail"),GuestHUD->RegionImage->GetBrush().GetResourceObject());
	HostHUD->ViewModel=nullptr; GuestHUD->ViewModel=nullptr;
	TestTrue(TEXT("World change clears region presentation"),HostVM->GetRegions().IsEmpty()&&HostVM->GetSelectedRegionId().IsNone());
	return true;
}
#endif
