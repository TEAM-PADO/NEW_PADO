// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Station/Struct/PDStationSnapshot.h"
#include "Internationalization/Text.h"
#include "Misc/AutomationTest.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "UI/Station/PDStationSettlementWidget.h"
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

namespace PDStationTests
{
	FString KeyOf(const FText& Text)
	{
		FName TableId;
		FString Key;
		FTextInspector::GetTableIdAndKey(Text, TableId, Key);
		return Key;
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

	// 정거장 교환 완료·나가기 사유는 "프로필"이 들어가도 출격 거절 문구로 바뀌면 안 된다.
	TestEqual(TEXT("Exchange needs an open station"), KeyOf(UPDStationViewModel::ReasonText(TEXT("열린 정거장에서 프로필 초기화 후 교환 완료를 확인할 수 있습니다."))), FString(TEXT("Station.Reason.ExchangeNotOpen")));
	TestEqual(TEXT("Leave needs an open station"), KeyOf(UPDStationViewModel::ReasonText(TEXT("열린 정거장에서 프로필 초기화 후 나갈 수 있습니다."))), FString(TEXT("Station.Reason.LeaveNotOpen")));
	TestEqual(TEXT("Host needs every exchange"), KeyOf(UPDStationViewModel::ReasonText(TEXT("전원 교환 완료 후 호스트가 종료할 수 있습니다."))), FString(TEXT("Station.Reason.HostNeedsExchange")));
	TestEqual(TEXT("Already leaving"), KeyOf(UPDStationViewModel::ReasonText(TEXT("참가 상태가 없거나 나가기가 진행 중입니다."))), FString(TEXT("Station.Reason.Leaving")));
	TestEqual(TEXT("Leave by non-member"), KeyOf(UPDStationViewModel::ReasonText(TEXT("정거장 명단에 등록된 참가자만 나갈 수 있습니다."))), FString(TEXT("Station.Reason.NotParticipant")));
	TestEqual(TEXT("Close by non-member"), KeyOf(UPDStationViewModel::ReasonText(TEXT("정거장 참가자만 종료를 요청할 수 있습니다."))), FString(TEXT("Station.Reason.NotParticipant")));
	TestEqual(TEXT("Roster not synced"), KeyOf(UPDStationViewModel::ReasonText(TEXT("참가자 명단이 아직 동기화되지 않았습니다."))), FString(TEXT("Station.Reason.Syncing")));
	TestEqual(TEXT("Base map missing"), KeyOf(UPDStationViewModel::ReasonText(TEXT("유효한 별도 개인 거점 맵과 세션 서브시스템이 필요합니다."))), FString(TEXT("Station.Reason.BaseUnavailable")));
	TestEqual(TEXT("Session busy"), KeyOf(UPDStationViewModel::ReasonText(TEXT("다른 세션 작업이 진행 중입니다. 나가기를 다시 요청하세요."))), FString(TEXT("Station.Reason.SessionBusy")));
	TestEqual(TEXT("Party profile still initializing"), KeyOf(UPDStationViewModel::ReasonText(TEXT("참가자의 프로필 초기화가 진행 중입니다."))), FString(TEXT("Station.Reason.PartyProfileNotReady")));
	TestEqual(TEXT("Station-only request"), KeyOf(UPDStationViewModel::ReasonText(TEXT("정거장에서만 요청할 수 있습니다."))), FString(TEXT("Station.Reason.NotStation")));
	TestEqual(TEXT("Exit save failure ignores the sentence"), KeyOf(UPDStationViewModel::ReasonText(TEXT("프로필 저장에 실패했습니다."), TEXT("ExitSave"))), FString(TEXT("Station.Reason.ExitSaveFailed")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationMembersTest, "PADO.UI.Station.Members",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStationMembersTest::RunTest(const FString& Parameters)
{
	FPDStationSnapshot Snapshot;
	FPDStationParticipant& Guest = Snapshot.Participants.AddDefaulted_GetRef();
	Guest.bReady = true;
	Guest.bExchangeComplete = true;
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
	TestTrue(TEXT("Guest keeps exchange state"), Members[1].bExchangeComplete && !Members[0].bExchangeComplete);
	TestTrue(TEXT("Guest keeps leaving state"), Members[1].bLeaving && !Members[0].bLeaving);
	TestFalse(TEXT("No local member without a local player state"), Members[0].bLocal || Members[1].bLocal);
	TestEqual(TEXT("Missing player state uses the fallback name"), PDStationTests::KeyOf(Members[1].Name), FString(TEXT("Station.Member.Unknown")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationSettlementTest, "PADO.UI.Station.Settlement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDStationSettlementTest::RunTest(const FString&)
{
	auto* VM = NewObject<UPDStationViewModel>();
	VM->AddToRoot();
	VM->bInStation = true;
	VM->bLocalHost = true;
	VM->Members.AddDefaulted();
	VM->Members[0].Name = FText::FromString(TEXT("Host"));
	VM->Members[0].bHost = VM->Members[0].bLocal = true;
	TestFalse(TEXT("Exchange cannot be confirmed before the first raid"), VM->CanConfirmExchange());
	VM->HandleFlowStateChanged(EPDGameFlowState::RaidLoading);
	VM->HandleFlowStateChanged(EPDGameFlowState::Station);
	TestFalse(TEXT("Failed initial loading does not count as a completed raid"), VM->IsPostRaidExchange());
	VM->HandleFlowStateChanged(EPDGameFlowState::RaidActive);
	VM->HandleFlowStateChanged(EPDGameFlowState::ReturningToStation);
	VM->HandleFlowStateChanged(EPDGameFlowState::Station);
	TestTrue(TEXT("Actual raid return enables confirmation"), VM->CanConfirmExchange());
	TestFalse(TEXT("Host cannot finish before every participant confirms"), VM->CanFinishSession());
	VM->Members[0].bExchangeComplete = true;
	TestTrue(TEXT("Host can finish after everyone confirms"), VM->CanFinishSession());
	VM->bLocalHost = false;
	TestFalse(TEXT("Guest cannot finish the session"), VM->CanFinishSession());
	VM->bLocalHost = true;
	VM->bExitRequested = true;
	VM->Phase = EPDStationPhase::Closing;
	TestEqual(TEXT("Closing does not falsely report save success"), PDStationTests::KeyOf(VM->GetSettlementStatusText()), FString(TEXT("Station.Settlement.Saving")));
	VM->HandleRequestResult(TEXT("ExitSave"), false, TEXT("Save failed"));
	TestTrue(TEXT("Final save failure allows the existing server retry"), VM->CanFinishSession());
	VM->bExitSaveFailed = false;
	VM->bLocalExchangeComplete = true;
	VM->ClearNotice();
	VM->Phase = EPDStationPhase::StationOpen;
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	auto* Screen = CreateWidget<UPDStationSettlementWidget>(Instance, UPDStationSettlementWidget::StaticClass());
	Screen->AddToRoot();
	const auto SlateWidget = Screen->TakeWidget();
	Screen->ViewModel = VM;
	Screen->Refresh();
	TestTrue(TEXT("S20 hides the departure screen's exchange entry"), Screen->ExchangeButton && Screen->ExchangeButton->GetVisibility() == ESlateVisibility::Collapsed);
	TestTrue(TEXT("Host finish button is available"), Screen->StartButton && Screen->StartButton->GetIsEnabled());
	if (FApp::CanEverRender())
	{
		FWidgetRenderer Renderer(false);
		if (auto* Target = Renderer.DrawWidget(SlateWidget, FVector2D(1280,720)))
		{
			FBufferArchive Bytes;
			if (FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes))
				TestTrue(TEXT("S20 screenshot saved"), FFileHelper::SaveArrayToFile(Bytes, *(FPaths::ProjectSavedDir() / TEXT("Automation/StationSettlement.png"))));
		}
	}
	Screen->RemoveFromRoot();
	UWorld* World = Instance->GetWorld();
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	Instance->RemoveFromRoot();
	VM->HandleFlowStateChanged(EPDGameFlowState::PersonalBase);
	TestFalse(TEXT("A new session clears previous return eligibility"), VM->IsPostRaidExchange());
	VM->RemoveFromRoot();
	return true;
}

#endif
