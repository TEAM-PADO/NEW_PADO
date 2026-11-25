// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Station/Struct/PDStationSnapshot.h"
#include "Internationalization/Text.h"
#include "Misc/AutomationTest.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "UI/Station/PDStationExitVoteWidget.h"
#include "UI/Station/PDStationOutfitWidget.h"
#include "UI/Common/PDButtonBase.h"
#include "ICommonInputModule.h"
#include "CommonInputSettings.h"
#include "Engine/GameInstance.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Slate/WidgetRenderer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Serialization/BufferArchive.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "CommonTextBlock.h"
#include "Components/VerticalBox.h"

namespace PDStationTests
{
	FString KeyOf(const FText& Text)
	{
		FName TableId;
		FString Key;
		FTextInspector::GetTableIdAndKey(Text, TableId, Key);
		return Key;
	}

	/** 값을 끼운 문구는 끼우기 전 원문의 키다. 끼우지 않은 문구는 KeyOf와 같다. */
	FString FormatKeyOf(const FText& Text)
	{
		TArray<FHistoricTextFormatData> Formats;
		FTextInspector::GetHistoricFormatData(Text, Formats);
		return Formats.Num() > 0 ? KeyOf(Formats[0].SourceFmt.GetSourceText()) : KeyOf(Text);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationReasonTextTest, "PADO.UI.Station.ReasonText",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStationReasonTextTest::RunTest(const FString& Parameters)
{
	using PDStationTests::KeyOf;

	// 네트워크 코어의 실제 거절 문장과 화면 문구 키가 짝지어지는지 확인한다.
	TestEqual(TEXT("Not a station"), KeyOf(UPDStationViewModel::ReasonText(TEXT("The current world is not a station."))), FString(TEXT("Station.Reason.NotStation")));
	TestEqual(TEXT("Station closed"), KeyOf(UPDStationViewModel::ReasonText(TEXT("Ready requests are only allowed in an open station."))), FString(TEXT("Station.Reason.NotOpen")));
	TestEqual(TEXT("Not participant"), KeyOf(UPDStationViewModel::ReasonText(TEXT("The requester is not a station participant."))), FString(TEXT("Station.Reason.NotParticipant")));
	TestEqual(TEXT("Not host"), KeyOf(UPDStationViewModel::ReasonText(TEXT("Only the station host can start the raid."))), FString(TEXT("Station.Reason.NotHost")));
	TestEqual(TEXT("Not all ready"), KeyOf(UPDStationViewModel::ReasonText(TEXT("Every station participant must be ready before starting."))), FString(TEXT("Station.Reason.NotAllReady")));
	TestEqual(TEXT("Still entering"), KeyOf(UPDStationViewModel::ReasonText(TEXT("A participant is still entering the station."))), FString(TEXT("Station.Reason.Entering")));
	TestEqual(TEXT("Profile not submitted"), KeyOf(UPDStationViewModel::ReasonText(TEXT("개인 프로필을 제출하고 서버 초기화를 완료한 뒤 준비할 수 있습니다."))), FString(TEXT("Station.Reason.ProfileNotReady")));
	TestEqual(TEXT("Party profile missing"), KeyOf(UPDStationViewModel::ReasonText(TEXT("참가자의 서버 프로필 초기화가 필요합니다."))), FString(TEXT("Station.Reason.PartyProfileNotReady")));
	TestEqual(TEXT("Unknown reason"), KeyOf(UPDStationViewModel::ReasonText(TEXT("Something new happened."))), FString(TEXT("Station.Reason.Unknown")));

	// 정거장 나가기·종료 투표 사유는 "프로필"이 들어가도 출격 거절 문구로 바뀌면 안 된다.
	TestEqual(TEXT("Leave needs an open station"), KeyOf(UPDStationViewModel::ReasonText(TEXT("열린 정거장에서 프로필 초기화 후 나갈 수 있습니다."))), FString(TEXT("Station.Reason.LeaveNotOpen")));
	TestEqual(TEXT("Vote already running"), KeyOf(UPDStationViewModel::ReasonText(TEXT("종료 투표가 이미 진행 중입니다."))), FString(TEXT("Station.Reason.VoteInProgress")));
	TestEqual(TEXT("Vote retry wait"), KeyOf(UPDStationViewModel::ReasonText(TEXT("투표 취소 후 10초가 지나야 다시 요청할 수 있습니다."))), FString(TEXT("Station.Reason.VoteRetryWait")));
	TestEqual(TEXT("Late vote response"), KeyOf(UPDStationViewModel::ReasonText(TEXT("현재 진행 중인 투표에 대한 응답만 허용됩니다."))), FString(TEXT("Station.Reason.VoteExpired")));
	TestEqual(TEXT("Only host cancels"), KeyOf(UPDStationViewModel::ReasonText(TEXT("호스트만 현재 진행 중인 종료 투표를 취소할 수 있습니다."))), FString(TEXT("Station.Reason.NotHost")));
	TestEqual(TEXT("Raid leave outside an active raid"), KeyOf(UPDStationViewModel::ReasonText(TEXT("진행 중인 본인 레이드에서만 나가기를 요청할 수 있습니다."), TEXT("LeaveRaid"))), FString(TEXT("Station.Reason.RaidLeaveNotAllowed")));
	TestEqual(TEXT("Raid leave without a menu map"), KeyOf(UPDStationViewModel::ReasonText(TEXT("코어 Controller와 유효한 메인 메뉴 설정이 필요합니다."), TEXT("LeaveRaid"))), FString(TEXT("Station.Reason.BaseUnavailable")));
	TestEqual(TEXT("Already leaving"), KeyOf(UPDStationViewModel::ReasonText(TEXT("참가 상태가 없거나 나가기가 진행 중입니다."))), FString(TEXT("Station.Reason.Leaving")));
	TestEqual(TEXT("Leave by non-member"), KeyOf(UPDStationViewModel::ReasonText(TEXT("정거장 명단에 등록된 참가자만 나갈 수 있습니다."))), FString(TEXT("Station.Reason.NotParticipant")));
	TestEqual(TEXT("Close by non-member"), KeyOf(UPDStationViewModel::ReasonText(TEXT("정거장 참가자만 종료를 요청할 수 있습니다."))), FString(TEXT("Station.Reason.NotParticipant")));
	TestEqual(TEXT("Roster not synced"), KeyOf(UPDStationViewModel::ReasonText(TEXT("참가자 명단이 아직 동기화되지 않았습니다."))), FString(TEXT("Station.Reason.Syncing")));
	TestEqual(TEXT("Menu map missing"), KeyOf(UPDStationViewModel::ReasonText(TEXT("캠프·레이드와 다른 유효한 메인 메뉴 맵과 세션 서브시스템이 필요합니다."))), FString(TEXT("Station.Reason.BaseUnavailable")));
	TestEqual(TEXT("Session busy"), KeyOf(UPDStationViewModel::ReasonText(TEXT("다른 세션 작업이 진행 중입니다. 나가기를 다시 요청하세요."))), FString(TEXT("Station.Reason.SessionBusy")));
	TestEqual(TEXT("Party profile still initializing"), KeyOf(UPDStationViewModel::ReasonText(TEXT("참가자의 프로필 초기화가 진행 중입니다."))), FString(TEXT("Station.Reason.PartyProfileNotReady")));
	TestEqual(TEXT("Station-only request"), KeyOf(UPDStationViewModel::ReasonText(TEXT("정거장에서만 요청할 수 있습니다."))), FString(TEXT("Station.Reason.NotStation")));
	TestEqual(TEXT("Exit save failure ignores the sentence"), KeyOf(UPDStationViewModel::ReasonText(TEXT("프로필 저장에 실패했습니다."), TEXT("ExitSave"))), FString(TEXT("Station.Reason.ExitSaveFailed")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationFlowFailureTest, "PADO.UI.Station.FlowFailureCodes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDStationFlowFailureTest::RunTest(const FString&)
{
	auto* Instance = NewObject<UGameInstance>(GEngine); Instance->AddToRoot(); Instance->InitializeStandalone();
	auto* World = Instance->GetWorld();
	auto* Viewport = NewObject<UGameViewportClient>(GEngine); Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	FString Error; auto* Player = Instance->CreateLocalPlayer(0, Error, false);
	auto* VM = NewObject<UPDStationViewModel>(); VM->AddToRoot(); VM->InitializeViewModel(Player);
	auto* Flow = Instance->GetSubsystem<UPDGameFlowSubsystem>();
	ON_SCOPE_EXIT { VM->DeinitializeViewModel(); VM->RemoveFromRoot(); Instance->Shutdown();
		GEngine->DestroyWorldContext(World); World->DestroyWorld(false); Instance->RemoveFromRoot(); };
	if (!TestNotNull(TEXT("Local GameFlow"), Flow)) return false;
	// 소유 Controller가 없는 실제 동기 거절도 구독한 수신부가 처리한다.
	VM->bExitRequested = VM->bRequestPending = true;
	Flow->RequestLeaveSession();
	TestFalse(TEXT("Synchronous leave failure releases pending UI"), VM->bRequestPending);
	TestEqual(TEXT("Missing controller uses result code"), PDStationTests::KeyOf(VM->GetNoticeText()), FString(TEXT("Station.Reason.FlowUnavailable")));
	FPDSessionOperationResult Result;
	Result.RequestId = Flow->GetActiveRequestId(); Result.Operation = EPDSessionOperation::ReturnToMenu;
	Result.Error = TEXT("Only the station host can start the raid.");
	for (const auto& Mapping : TArray<TPair<EPDSessionResultCode, const TCHAR*>>{
		{EPDSessionResultCode::OperationInProgress, TEXT("Station.Reason.SessionBusy")},
		{EPDSessionResultCode::InvalidMapConfiguration, TEXT("Station.Reason.BaseUnavailable")},
		{EPDSessionResultCode::TravelFailed, TEXT("Station.Reason.TravelFailed")},
		{EPDSessionResultCode::ConnectionLost, TEXT("Station.Reason.Unknown")}})
	{
		VM->bExitRequested = VM->bRequestPending = true; Result.Code = Mapping.Key;
		Flow->OnFlowFailureDetailed.Broadcast(Result);
		TestEqual(TEXT("Code selects notice regardless of Error"), PDStationTests::KeyOf(VM->GetNoticeText()), FString(Mapping.Value));
		TestTrue(TEXT("Leave failure releases both pending flags"), !VM->bExitRequested && !VM->bRequestPending);
	}
	VM->bExitRequested = VM->bRequestPending = true;
	Flow->OnFlowFailed.Broadcast(TEXT("Only the station host"));
	TestTrue(TEXT("Legacy event is no longer subscribed"), VM->bRequestPending);
	auto Unrelated = Result; Unrelated.RequestId = FGuid::NewGuid(); Flow->OnFlowFailureDetailed.Broadcast(Unrelated);
	TestTrue(TEXT("Stale request cannot release leave UI"), VM->bRequestPending);
	for (const auto Operation : {EPDSessionOperation::Search, EPDSessionOperation::Join, EPDSessionOperation::Password, EPDSessionOperation::JoinCleanup})
	{
		Unrelated = Result; Unrelated.Operation = Operation; Flow->OnFlowFailureDetailed.Broadcast(Unrelated);
		TestTrue(TEXT("Unrelated operation cannot release leave UI"), VM->bRequestPending);
	}
	// 승인 후 복귀 요청 ID가 바뀌어도 최초 Leave ID에 고정되지 않는다.
	const auto PreviousReturn = Result;
	VM->bExitRequested = false;
	Flow->RequestLeaveSession();
	Result.RequestId = Flow->GetActiveRequestId();
	TestTrue(TEXT("Core request context changed"), Result.RequestId != PreviousReturn.RequestId);
	VM->bExitRequested = VM->bRequestPending = true;
	Flow->OnFlowFailureDetailed.Broadcast(PreviousReturn);
	TestTrue(TEXT("Previous leave context cannot release current return"), VM->bRequestPending);
	Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestFalse(TEXT("ReturnToMenu accepts the current changed request ID"), VM->bRequestPending);
	VM->bExitRequested = VM->bRequestPending = true;
	Unrelated = Result; Unrelated.Code = EPDSessionResultCode::Success; Flow->OnFlowFailureDetailed.Broadcast(Unrelated);
	TestTrue(TEXT("Success is not a failure"), VM->bRequestPending);
	Result.Operation = EPDSessionOperation::Connection; Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestFalse(TEXT("Current connection failure releases leave UI"), VM->bRequestPending);
	VM->NoticeText = FText::GetEmpty(); Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestTrue(TEXT("Completed leave ignores duplicate failure"), VM->GetNoticeText().IsEmpty());
	VM->DeinitializeViewModel(); VM->bExitRequested = VM->bRequestPending = true;
	Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestTrue(TEXT("Teardown removes detailed subscription"), VM->bRequestPending);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationMembersTest, "PADO.UI.Station.Members",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStationMembersTest::RunTest(const FString& Parameters)
{
	FPDStationSnapshot Snapshot;
	FPDStationParticipant& Guest = Snapshot.Participants.AddDefaulted_GetRef();
	Guest.bReady = true;
	Guest.ExitVoteResponse = EPDStationExitVoteResponse::Agree;
	Guest.bLeaving = true;
	FPDStationParticipant& Host = Snapshot.Participants.AddDefaulted_GetRef();
	Host.bHost = true;

	const TArray<FPDStationMemberView> Members = UPDStationViewModel::BuildMembers(Snapshot, nullptr);
	if (!TestEqual(TEXT("Member count"), Members.Num(), 2))
	{
		return false;
	}
	TestTrue(TEXT("Host is listed first"), Members[0].bHost);
	TestFalse(TEXT("Host is not ready"), Members[0].bReady);
	TestTrue(TEXT("Guest keeps ready state"), Members[1].bReady);
	TestTrue(TEXT("Guest keeps exit vote response"), Members[1].ExitVoteResponse == EPDStationExitVoteResponse::Agree
		&& Members[0].ExitVoteResponse == EPDStationExitVoteResponse::Pending);
	TestTrue(TEXT("Guest keeps leaving state"), Members[1].bLeaving && !Members[0].bLeaving);
	TestFalse(TEXT("No local member without a local player state"), Members[0].bLocal || Members[1].bLocal);
	TestEqual(TEXT("Missing player state uses the fallback name"), PDStationTests::KeyOf(Members[1].Name), FString(TEXT("Station.Member.Unknown")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationExitVoteTest, "PADO.UI.Station.ExitVote",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDStationExitVoteTest::RunTest(const FString&)
{
	using PDStationTests::KeyOf;
	auto* VM = NewObject<UPDStationViewModel>();
	VM->AddToRoot();
	VM->bInStation = true;
	VM->bLocalHost = true;
	VM->Phase = EPDStationPhase::StationOpen;
	VM->Members.SetNum(2);
	VM->Members[0].Name = FText::FromString(TEXT("Host"));
	VM->Members[0].bHost = VM->Members[0].bLocal = true;
	VM->Members[1].Name = FText::FromString(TEXT("Guest"));

	// 교환 완료 없이도 방장은 열린 정거장에서 종료 투표를 시작할 수 있다(예전에는 영원히 막혔다).
	TestTrue(TEXT("Host can start the exit vote without any exchange check"), VM->CanStartExitVote());
	TestTrue(TEXT("Host leave means starting the vote"), VM->CanLeaveStation());
	TestEqual(TEXT("Idle host guidance"), KeyOf(VM->GetExitVoteStatusText()), FString(TEXT("Station.Vote.IdleHost")));

	// 투표 중: 방장은 다시 시작하지 못하고 취소만 한다. 동의 수는 나가는 참가자를 빼고 센다.
	VM->ExitVoteId = FGuid::NewGuid();
	VM->ExitVoteState = EPDStationExitVoteState::Voting;
	VM->Members[0].ExitVoteResponse = EPDStationExitVoteResponse::Agree;
	TestFalse(TEXT("Host cannot start a second vote"), VM->CanStartExitVote());
	TestFalse(TEXT("Host cannot leave alone during the vote"), VM->CanLeaveStation());
	TestTrue(TEXT("Host can cancel the running vote"), VM->CanCancelExitVote());
	TestFalse(TEXT("Host does not answer its own vote"), VM->CanRespondExitVote());
	TestEqual(TEXT("Agree count"), VM->GetExitVoteAgreeCount(), 1);
	TestEqual(TEXT("Voter count"), VM->GetExitVoteVoterCount(), 2);
	TestEqual(TEXT("Host waits for answers"), PDStationTests::FormatKeyOf(VM->GetExitVoteStatusText()), FString(TEXT("Station.Vote.WaitingHost")));
	TestEqual(TEXT("HUD status shows the vote"), PDStationTests::FormatKeyOf(VM->GetStatusText()), FString(TEXT("Station.Status.ExitVote")));

	// 참가자: 응답할 수 있고, 혼자 나가기도 막지 않는다(서버가 투표 대상에서 뺀다).
	VM->bLocalHost = false;
	TestTrue(TEXT("Guest can answer"), VM->CanRespondExitVote());
	TestFalse(TEXT("Guest cannot cancel"), VM->CanCancelExitVote());
	TestTrue(TEXT("Guest can still leave alone"), VM->CanLeaveStation());
	TestEqual(TEXT("Guest is asked"), PDStationTests::FormatKeyOf(VM->GetExitVoteStatusText()), FString(TEXT("Station.Vote.Asking")));
	VM->LocalExitVoteResponse = EPDStationExitVoteResponse::Agree;
	TestEqual(TEXT("Agreed guest waits"), PDStationTests::FormatKeyOf(VM->GetExitVoteStatusText()), FString(TEXT("Station.Vote.WaitingAgreed")));
	VM->bLocalLeaving = true;
	TestFalse(TEXT("Leaving guest cannot answer"), VM->CanRespondExitVote());
	VM->bLocalLeaving = false;

	// 끝난 투표는 마지막 결과를 남기고, 출격으로 정거장이 닫히면 투표하지 않는다.
	VM->ExitVoteState = EPDStationExitVoteState::Rejected;
	TestFalse(TEXT("Ended vote is not active"), VM->IsExitVoteActive());
	TestEqual(TEXT("Rejected result"), KeyOf(VM->GetExitVoteStatusText()), FString(TEXT("Station.Vote.Rejected")));
	VM->ExitVoteState = EPDStationExitVoteState::TimedOut;
	TestEqual(TEXT("Timed out result"), KeyOf(VM->GetExitVoteStatusText()), FString(TEXT("Station.Vote.TimedOut")));
	VM->Phase = EPDStationPhase::Closing;
	TestEqual(TEXT("Approved vote closes the session"), KeyOf(VM->GetExitVoteStatusText()), FString(TEXT("Station.Vote.Closing")));
	VM->Phase = EPDStationPhase::TravellingToRaid;
	VM->bLocalHost = true;
	TestFalse(TEXT("No vote while travelling to the raid"), VM->CanStartExitVote());

	// 종료 저장은 이동을 막지 않는다. 성공 경고는 안내로 남기지 않고, 실패는 마지막 완료 저장 안내로 바꾼다.
	VM->HandleRequestResult(TEXT("ExitSave"), true, TEXT("저장 중에 게임을 종료하면 최신 데이터가 저장되지 않을 수 있습니다."));
	TestTrue(TEXT("Exit save warning is not a rejection"), VM->GetNoticeText().IsEmpty());
	VM->HandleRequestResult(TEXT("ExitSave"), false, TEXT("Save failed"));
	TestEqual(TEXT("Exit save failure notice"), KeyOf(VM->GetNoticeText()), FString(TEXT("Station.Reason.ExitSaveFailed")));
	VM->HandleRequestResult(TEXT("Clothing"), true, FString());
	TestEqual(TEXT("Outfit save leaves the station notice alone"), KeyOf(VM->GetNoticeText()), FString(TEXT("Station.Reason.ExitSaveFailed")));
	VM->ClearNotice();

	// S20 화면: 참가자는 동의·반대, 방장은 취소 버튼만 본다.
	VM->Phase = EPDStationPhase::StationOpen;
	VM->ExitVoteState = EPDStationExitVoteState::Voting;
	VM->bLocalHost = false;
	VM->LocalExitVoteResponse = EPDStationExitVoteResponse::Pending;
	VM->Members[1].bLocal = true;
	VM->Members[0].bLocal = false;
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	auto* Screen = CreateWidget<UPDStationExitVoteWidget>(Instance, UPDStationExitVoteWidget::StaticClass());
	Screen->AddToRoot();
	const auto SlateWidget = Screen->TakeWidget();
	Screen->ViewModel = VM;
	Screen->Refresh();
	TestTrue(TEXT("Guest sees agree"), Screen->AgreeButton && Screen->AgreeButton->GetVisibility() == ESlateVisibility::Visible && Screen->AgreeButton->GetIsEnabled());
	TestTrue(TEXT("Guest sees disagree"), Screen->DisagreeButton && Screen->DisagreeButton->GetVisibility() == ESlateVisibility::Visible);
	TestTrue(TEXT("Guest has no host vote button"), Screen->HostVoteButton && Screen->HostVoteButton->GetVisibility() == ESlateVisibility::Collapsed);
	const auto CheckResponseStyle = [&]
	{
		for (UWidget* Child : Screen->MemberList->GetAllChildren())
			if (const auto* Line = Cast<UCommonTextBlock>(Child))
				TestEqual(TEXT("Vote response keeps its light-panel text colour after refresh"),
					Line->GetColorAndOpacity(), Screen->MemberTemplate->GetColorAndOpacity());
	};
	CheckResponseStyle();
	VM->Members[1].ExitVoteResponse = EPDStationExitVoteResponse::Disagree;
	Screen->Refresh();CheckResponseStyle();
	VM->Members[1].ExitVoteResponse = EPDStationExitVoteResponse::Pending;
	Screen->Refresh();
	if (FApp::CanEverRender())
	{
		FWidgetRenderer Renderer(false);
		// 새로 만든 참가자 줄은 첫 그리기에서 크기가 정해진다. 실제 화면처럼 한 프레임 뒤를 저장한다.
		Renderer.DrawWidget(SlateWidget, FVector2D(1280,720));
		if (auto* Target = Renderer.DrawWidget(SlateWidget, FVector2D(1280,720)))
		{
			FBufferArchive Bytes;
			if (FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes))
				TestTrue(TEXT("S20 screenshot saved"), FFileHelper::SaveArrayToFile(Bytes, *(FPaths::ProjectSavedDir() / TEXT("Automation/StationExitVote.png"))));
		}
	}
	VM->bLocalHost = true;
	Screen->Refresh();
	TestTrue(TEXT("Host does not answer"), Screen->AgreeButton && Screen->AgreeButton->GetVisibility() == ESlateVisibility::Collapsed);
	TestTrue(TEXT("Host can cancel from S20"), Screen->HostVoteButton && Screen->HostVoteButton->GetVisibility() == ESlateVisibility::Visible && Screen->HostVoteButton->GetIsEnabled());
	Screen->RemoveFromRoot();
	UWorld* World = Instance->GetWorld();
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	Instance->RemoveFromRoot();
	VM->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationOutfitSaveResultTest, "PADO.UI.Station.OutfitSaveResult",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStationOutfitSaveResultTest::RunTest(const FString& Parameters)
{
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	ON_SCOPE_EXIT
	{
		UWorld* World = Instance->GetWorld();
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
	};

	auto* Screen = CreateWidget<UPDStationOutfitWidget>(Instance, UPDStationOutfitWidget::StaticClass());
	if (!TestNotNull(TEXT("Outfit screen"), Screen)) return false;
	const auto SlateWidget = Screen->TakeWidget();
	Screen->ActivateWidget();
	ON_SCOPE_EXIT { Screen->DeactivateWidget(); };

	Screen->bSaving = true;
	Screen->HandleSaveResult(TEXT("Clothing"), false, TEXT("Save failed"));
	TestTrue(TEXT("Failed save keeps the outfit screen open"), Screen->IsActivated());
	TestFalse(TEXT("Failed save allows retry"), Screen->bSaving);

	Screen->bSaving = true;
	Screen->HandleSaveResult(TEXT("Clothing"), true, FString());
	TestFalse(TEXT("Successful save closes the outfit screen"), Screen->IsActivated());
	TestTrue(TEXT("Confirmed preview is kept until replication"), Screen->bSaveConfirmed);
	return true;
}

#endif
