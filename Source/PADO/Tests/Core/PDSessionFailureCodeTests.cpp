#if WITH_DEV_AUTOMATION_TESTS

#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Session/PDSessionAccess.h"
#include "Core/Session/PDSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "Online/OnlineSessionNames.h"
#include "OnlineSessionSettings.h"
#include "Tests/Core/PDSessionFailureTestReceiver.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSessionFailureCodeTest, "PADO.Core.Session.FailureCodes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 실제 Steam·사용자 저장 없이 코드 보존·구형 이벤트 호환·기존 참가 복구 경계를 검증합니다. */
bool FPDSessionFailureCodeTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("서버 비밀번호 오답"), PDSessionAccess::ClassifyServerRejection(PDSessionAccess::IncorrectPasswordError),
		EPDSessionResultCode::PasswordIncorrect);
	TestEqual(TEXT("서버 재시도 대기"), PDSessionAccess::ClassifyServerRejection(PDSessionAccess::PasswordCooldownError),
		EPDSessionResultCode::PasswordCooldown);
	TestEqual(TEXT("정원 초과"), PDSessionAccess::ClassifyServerRejection(TEXT("The session is full.")), EPDSessionResultCode::SessionFull);
	TestEqual(TEXT("참가 마감"), PDSessionAccess::ClassifyServerRejection(TEXT("The station is no longer accepting new players.")), EPDSessionResultCode::JoinClosed);
	TestEqual(TEXT("엔진 접두사 제거"), PDSessionAccess::ClassifyServerRejection(FString(TEXT("PreLogin failure: ")) + PDSessionAccess::IncorrectPasswordError),
		EPDSessionResultCode::PasswordIncorrect);
	TestEqual(TEXT("일반 단어를 서버 오류로 오분류하지 않음"), PDSessionAccess::ClassifyServerRejection(TEXT("A full texture cache or incorrect file is unrelated.")),
		EPDSessionResultCode::UnknownFailure);
	TestEqual(TEXT("알 수 없는 서버 문자열"), PDSessionAccess::ClassifyServerRejection(TEXT("Unrecognized remote failure")), EPDSessionResultCode::UnknownFailure);
	TestEqual(TEXT("연결 시간 초과는 엔진 코드로 분류"), UPDGameFlowSubsystem::ClassifyNetworkFailure(ENetworkFailure::ConnectionTimeout, TEXT("localized")),
		EPDSessionResultCode::ConnectionTimeout);
	TestEqual(TEXT("서버 정원 거절은 포괄 네트워크 오류보다 우선"), UPDGameFlowSubsystem::ClassifyNetworkFailure(ENetworkFailure::PendingConnectionFailure, TEXT("The session is full.")),
		EPDSessionResultCode::SessionFull);
	TestEqual(TEXT("잘못된 맵 주소"), UPDGameFlowSubsystem::ClassifyTravelFailure(ETravelFailure::InvalidURL, TEXT("localized")), EPDSessionResultCode::InvalidMapConfiguration);
	TestEqual(TEXT("비밀번호 URL 값 제거"), PDSessionAccess::SanitizeError(TEXT("steam.user?PDPassword=Ab12?Other=1&PDPassword=Cd34")),
		FString(TEXT("steam.user?PDPassword=[REDACTED]?Other=1&PDPassword=[REDACTED]")));

	TStrongObjectPtr<UGameInstance> Instance(NewObject<UGameInstance>());
	TStrongObjectPtr<UPDSessionSubsystem> Session(NewObject<UPDSessionSubsystem>(Instance.Get()));
	TStrongObjectPtr<UPDGameFlowSubsystem> Flow(NewObject<UPDGameFlowSubsystem>(Instance.Get()));
	TStrongObjectPtr<UPDSessionFailureTestReceiver> Receiver(NewObject<UPDSessionFailureTestReceiver>());
	Session->OnOperationCompleteDetailed.AddDynamic(Receiver.Get(), &UPDSessionFailureTestReceiver::HandleSession);
	Session->OnCreateComplete.AddDynamic(Receiver.Get(), &UPDSessionFailureTestReceiver::HandleLegacyOperation);
	Session->OnJoinComplete.AddDynamic(Receiver.Get(), &UPDSessionFailureTestReceiver::HandleLegacyOperation);
	Session->OnFindComplete.AddDynamic(Receiver.Get(), &UPDSessionFailureTestReceiver::HandleLegacySearch);
	Flow->OnFlowFailureDetailed.AddDynamic(Receiver.Get(), &UPDSessionFailureTestReceiver::HandleFlow);
	Flow->OnFlowFailed.AddDynamic(Receiver.Get(), &UPDSessionFailureTestReceiver::HandleLegacyFlow);
	Flow->OnPasswordRejected.AddDynamic(Receiver.Get(), &UPDSessionFailureTestReceiver::HandleLegacyFlow);
	Session->CreateSession(FPDSessionSettings());
	TestEqual(TEXT("신형·구형 생성 실패 각 1회"), Receiver->SessionResults.Num(), 1);
	TestEqual(TEXT("구형 생성 실패 유지"), Receiver->LegacyErrors.Num(), 1);
	TestEqual(TEXT("문자열 추측 없이 OSS 미준비 코드"), Receiver->SessionResults.Last().Code, EPDSessionResultCode::ServiceUnavailable);
	TestTrue(TEXT("즉시 실패에도 식별자 있음"), Receiver->SessionResults.Last().RequestId.IsValid());

	Flow->SessionSubsystem = Session.Get();
	Session->OnOperationCompleteDetailed.AddDynamic(Flow.Get(), &UPDGameFlowSubsystem::HandleSessionOperationResult);
	Flow->BeginFlowRequest(EPDSessionOperation::Create);
	Flow->FlowState = EPDGameFlowState::CreatingSession;
	Session->Operation = UPDSessionSubsystem::EOperation::Creating;
	const FGuid ActiveSessionId = Session->ActiveRequestId;
	const FGuid ActiveFlowId = Flow->ActiveFlowRequestId;
	const int32 PreviousFlowFailures = Receiver->FlowResults.Num();
	Session->JoinSession(FBlueprintSessionResult());
	TestEqual(TEXT("중복 참가 거절 코드"), Receiver->SessionResults.Last().Code, EPDSessionResultCode::OperationInProgress);
	TestEqual(TEXT("중복 요청은 기존 OSS ID 유지"), Session->GetActiveRequestId(), ActiveSessionId);
	TestTrue(TEXT("거절된 요청은 별도 ID"), Receiver->SessionResults.Last().RequestId != ActiveSessionId);
	TestEqual(TEXT("다른 요청 거절로 현재 흐름 실패 통지 없음"), Receiver->FlowResults.Num(), PreviousFlowFailures);
	TestEqual(TEXT("기존 생성 계속 진행"), Flow->GetFlowState(), EPDGameFlowState::CreatingSession);
	Flow->RequestCreateStationSession(FPDSessionSettings(), FString());
	TestEqual(TEXT("GameFlow 중복 생성도 처리 중 코드"), Flow->GetLastFlowFailure().Code, EPDSessionResultCode::OperationInProgress);
	TestEqual(TEXT("중복 생성 거절로 원래 흐름 ID 유지"), Flow->GetActiveRequestId(), ActiveFlowId);
	TestEqual(TEXT("중복 생성 거절로 원래 흐름 단계 유지"), Flow->GetFlowState(), EPDGameFlowState::CreatingSession);
	Session->HandleJoinComplete(TEXT("UnrelatedSession"), EOnJoinSessionCompleteResult::SessionIsFull);
	TestTrue(TEXT("다른 세션 콜백은 현재 작업 유지"), Session->IsOperationInProgress());
	Session->HandleCreateComplete(NAME_GameSession, false);
	TestEqual(TEXT("원래 생성 요청 실패 코드 보존"), Flow->GetLastFlowFailure().Code, EPDSessionResultCode::CreateFailed);
	TestEqual(TEXT("상위 흐름 요청 ID 유지"), Flow->GetLastFlowFailure().RequestId, ActiveFlowId);
	FPDSessionOperationResult Stale = Session->GetLastOperationResult();
	Stale.RequestId = FGuid::NewGuid();
	Flow->FlowState = EPDGameFlowState::CreatingSession;
	Flow->HandleSessionOperationResult(Stale);
	TestEqual(TEXT("오래된 다른 요청의 결과 무시"), Flow->GetFlowState(), EPDGameFlowState::CreatingSession);
	/** 상태 통지 재진입으로 OSS가 먼저 바빠져도 이 Flow의 제출 거절은 누락하지 않습니다. */
	Session->Operation = UPDSessionSubsystem::EOperation::Creating;
	Flow->SubmittingSessionOperation = EPDSessionOperation::Create;
	Session->CreateSession(FPDSessionSettings());
	Flow->SubmittingSessionOperation = EPDSessionOperation::None;
	TestEqual(TEXT("직접 제출의 즉시 거절 코드 유지"), Flow->GetLastFlowFailure().Code, EPDSessionResultCode::OperationInProgress);
	TestEqual(TEXT("즉시 거절 후 Flow가 진행 중에 남지 않음"), Flow->GetFlowState(), EPDGameFlowState::MainMenu);
	TestTrue(TEXT("거절은 다른 OSS 작업을 취소하지 않음"), Session->IsOperationInProgress());
	Session->OnOperationCompleteDetailed.RemoveDynamic(Flow.Get(), &UPDGameFlowSubsystem::HandleSessionOperationResult);

	const EOnJoinSessionCompleteResult::Type JoinResults[] = { EOnJoinSessionCompleteResult::SessionIsFull,
		EOnJoinSessionCompleteResult::SessionDoesNotExist, EOnJoinSessionCompleteResult::AlreadyInSession,
		EOnJoinSessionCompleteResult::CouldNotRetrieveAddress, EOnJoinSessionCompleteResult::UnknownError };
	const EPDSessionResultCode Expected[] = { EPDSessionResultCode::SessionFull, EPDSessionResultCode::SessionUnavailable,
		EPDSessionResultCode::AlreadyInSession, EPDSessionResultCode::AddressUnavailable, EPDSessionResultCode::JoinFailed };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(JoinResults); ++Index)
	{
		Session->Operation = UPDSessionSubsystem::EOperation::Joining;
		Session->ActiveRequestId = FGuid::NewGuid();
		Session->HandleJoinComplete(NAME_GameSession, JoinResults[Index]);
		TestEqual(TEXT("OSS 원본 참가 결과 보존"), Session->GetLastOperationResult().Code, Expected[Index]);
		const int32 Completed = Receiver->SessionResults.Num();
		Session->HandleJoinComplete(NAME_GameSession, JoinResults[Index]);
		TestEqual(TEXT("중복 완료는 재통지하지 않음"), Receiver->SessionResults.Num(), Completed);
	}
	Session->Operation = UPDSessionSubsystem::EOperation::Finding;
	Session->ActiveSearch = MakeShared<FOnlineSessionSearch>();
	Session->ActiveRequestId = FGuid::NewGuid();
	Session->HandleFindComplete(true);
	TestEqual(TEXT("검색 결과 0개는 성공"), Session->GetLastOperationResult().Code, EPDSessionResultCode::Success);
	TestTrue(TEXT("빈 검색 목록 유지"), Session->GetLastOperationResult().Sessions.IsEmpty());
	TestEqual(TEXT("구형 검색 완료도 한 번"), Receiver->LegacySearchResults, 1);
	Flow->BeginFlowRequest(EPDSessionOperation::Search);
	Flow->FlowState = EPDGameFlowState::SearchingSessions;
	const int32 PreviousLegacyFailures = Receiver->LegacyErrors.Num();
	Flow->HandleFindSessionsComplete(false, {});
	TestEqual(TEXT("검색 실패는 코드형 상세 제공"), Flow->GetLastFlowFailure().Code, EPDSessionResultCode::SearchFailed);
	TestEqual(TEXT("구형 검색 실패를 OnFlowFailed로 중복 발행하지 않음"), Receiver->LegacyErrors.Num(), PreviousLegacyFailures);

	for (const EPDSessionResultCode PasswordCode : { EPDSessionResultCode::PasswordIncorrect, EPDSessionResultCode::PasswordCooldown })
	{
		Flow->BeginFlowRequest(EPDSessionOperation::Join);
		const FGuid JoinId = Flow->GetActiveRequestId();
		Flow->bHasPendingJoin = true;
		Flow->PendingJoin.Session.bRequiresPassword = true;
		Flow->PendingJoinPassword = TEXT("Ab12");
		Flow->BeginJoinRecovery(PasswordCode == EPDSessionResultCode::PasswordIncorrect
			? PDSessionAccess::IncorrectPasswordError : PDSessionAccess::PasswordCooldownError);
		TestEqual(TEXT("원래 참가 거절 코드 유지"), Flow->GetLastJoinFailure().Code, PasswordCode);
		TestTrue(TEXT("비밀번호 원문 제거 유지"), Flow->PendingJoinPassword.IsEmpty());
		Flow->bJoinCleanupInProgress = true;
		Flow->HandleFailedJoinDestroyComplete(false, TEXT("cleanup rejected"));
		TestEqual(TEXT("정리 실패 자체 코드"), Flow->GetLastFlowFailure().Code, EPDSessionResultCode::JoinCleanupFailed);
		TestEqual(TEXT("정리 실패에 최초 원인 포함"), Flow->GetLastFlowFailure().OriginalCode, PasswordCode);
		TestEqual(TEXT("정리 실패 후 원본 조회 유지"), Flow->GetLastJoinFailure().Code, PasswordCode);
		Flow->RequestJoinStation(FPDSessionEntry());
		TestEqual(TEXT("복구 중 거절은 상위 요청 ID를 바꾸지 않음"), Flow->GetActiveRequestId(), JoinId);
		TestEqual(TEXT("복구 중 새 참가 거절 코드"), Flow->GetLastFlowFailure().Code, EPDSessionResultCode::OperationInProgress);
		Flow->bJoinCleanupInProgress = true;
		Flow->HandleFailedJoinDestroyComplete(true, FString());
		TestEqual(TEXT("정리 성공 뒤에만 비밀번호 재입력"), Flow->GetFlowState(), EPDGameFlowState::AwaitingPassword);
		TestEqual(TEXT("재입력 실패 결과는 원래 참가 코드"), Flow->GetLastFlowFailure().Code, PasswordCode);
		TestEqual(TEXT("재입력 안내는 원래 참가 ID"), Flow->GetLastFlowFailure().RequestId, JoinId);
		const int32 Notices = Receiver->FlowResults.Num();
		Flow->HandleFailedJoinDestroyComplete(true, FString());
		TestEqual(TEXT("중복 정리 완료는 추가 실패 없음"), Receiver->FlowResults.Num(), Notices);
		Flow->CancelPendingJoin();
		TestEqual(TEXT("정상 취소를 실패로 통지하지 않음"), Receiver->FlowResults.Num(), Notices);
	}
	Flow->BeginFlowRequest(EPDSessionOperation::Join);
	Flow->bHasPendingJoin = true;
	Flow->PendingJoin.Session.bRequiresPassword = true;
	Flow->BeginJoinRecovery(TEXT("full disk is not a room rejection"));
	TestFalse(TEXT("모르는 오류를 비밀번호 재입력으로 오분류하지 않음"), Flow->bPasswordReentryAfterCleanup);
	Flow->bJoinCleanupInProgress = true;
	Flow->HandleFailedJoinDestroyComplete(true, FString());
	TestEqual(TEXT("일반 참가 실패는 메뉴로 복구"), Flow->GetFlowState(), EPDGameFlowState::MainMenu);
	TestFalse(TEXT("일반 실패는 후보 제거"), Flow->HasPendingJoin());
	return true;
}

#endif
