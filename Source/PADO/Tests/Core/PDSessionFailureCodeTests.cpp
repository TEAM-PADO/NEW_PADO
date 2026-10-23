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
#include "UObject/UnrealType.h"
#include "HAL/PlatformTime.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSessionFailureCodeTest, "PADO.Core.Session.FailureCodes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 실제 Steam·사용자 저장 없이 코드 보존·폐기 API 제거·기존 참가 복구 경계를 검증합니다. */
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
	/** @brief 접속 전 거절 메시지의 시간 필드는 서버와 클라이언트가 같은 형식으로 검증합니다. */
	double RemainingSeconds = 123.0;
	const FString TimedCooldown = PDSessionAccess::MakePasswordCooldownError(12.345);
	TestEqual(TEXT("시간이 있는 대기도 같은 코드"), PDSessionAccess::ClassifyServerRejection(TimedCooldown), EPDSessionResultCode::PasswordCooldown);
	TestTrue(TEXT("엔진 접두사가 있는 시간 해석"), PDSessionAccess::TryGetPasswordRetrySeconds(
		FString(TEXT("PreLogin failure: ")) + TimedCooldown, RemainingSeconds));
	TestTrue(TEXT("남은 밀리초의 왕복 보존"), FMath::IsNearlyEqual(RemainingSeconds, 12.345, 0.0011));
	TestFalse(TEXT("시간 없는 기존 서버 응답은 추정하지 않음"), PDSessionAccess::TryGetPasswordRetrySeconds(PDSessionAccess::PasswordCooldownError, RemainingSeconds));
	TestEqual(TEXT("시간 불명은 -1"), RemainingSeconds, -1.0);
	for (const TCHAR* InvalidValue : { TEXT(""), TEXT("-1"), TEXT("+1"), TEXT("NaN"), TEXT("inf"), TEXT("1.5"),
		TEXT("60001"), TEXT("99999999999999"), TEXT("1000 PDRetryAfterMs=2000"), TEXT("1000x") })
	{
		const FString InvalidError = FString(PDSessionAccess::PasswordCooldownError) + PDSessionAccess::PasswordRetryMetadata + InvalidValue;
		TestFalse(FString::Printf(TEXT("손상된 시간 거절: %s"), InvalidValue), PDSessionAccess::TryGetPasswordRetrySeconds(InvalidError, RemainingSeconds));
		TestEqual(TEXT("손상된 시간도 불명 처리"), RemainingSeconds, -1.0);
		TestEqual(TEXT("시간 손상으로 서버 대기 안내를 잃지 않음"), PDSessionAccess::ClassifyServerRejection(InvalidError), EPDSessionResultCode::PasswordCooldown);
	}
	TestFalse(TEXT("다른 거절의 가짜 시간은 무시"), PDSessionAccess::TryGetPasswordRetrySeconds(
		FString(PDSessionAccess::IncorrectPasswordError) + PDSessionAccess::PasswordRetryMetadata + TEXT("1000"), RemainingSeconds));
	TestTrue(TEXT("0초 필드 허용"), PDSessionAccess::TryGetPasswordRetrySeconds(PDSessionAccess::MakePasswordCooldownError(0.0), RemainingSeconds));
	TestEqual(TEXT("0초는 시간 불명이 아닌 만료"), RemainingSeconds, 0.0);
	TestEqual(TEXT("범위 밖 생성 요청은 기존 문구만 반환"), PDSessionAccess::MakePasswordCooldownError(61.0), FString(PDSessionAccess::PasswordCooldownError));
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
	/** @brief C++ 직접 호출인 완료 함수는 반영하지 않고 실제 동적 이벤트 수신 함수만 유지합니다. */
	const FName DirectCompletionFunctions[] =
	{
		TEXT("HandleCreateSessionComplete"), TEXT("HandleJoinSessionComplete"), TEXT("HandleFindSessionsComplete"),
		TEXT("HandleMenuReturnDestroyComplete"), TEXT("HandleFailedJoinDestroyComplete")
	};
	for (const FName Function : DirectCompletionFunctions)
	{
		TestNull(FString::Printf(TEXT("직접 완료 함수 반영 제거: %s"), *Function.ToString()), Flow->FindFunction(Function));
	}
	TestNotNull(TEXT("동적 OSS 결과 수신 함수 반영 유지"), Flow->FindFunction(TEXT("HandleSessionOperationResult")));
	TestNotNull(TEXT("동적 출격 승인 수신 함수 반영 유지"), Flow->FindFunction(TEXT("HandleRaidStartApproved")));
	/** @brief 폐기한 공개 API만 제거되고 현재 UI가 쓰는 결과 이벤트는 유지되는지 검사합니다. */
	for (const FName Property : { FName(TEXT("OnCreateComplete")), FName(TEXT("OnJoinComplete")),
		FName(TEXT("OnDestroyComplete")), FName(TEXT("OnFindComplete")) })
	{
		TestNull(FString::Printf(TEXT("구형 세션 완료 이벤트 제거: %s"), *Property.ToString()),
			FindFProperty<FProperty>(Session->GetClass(), Property));
	}
	TestNull(TEXT("구형 비밀번호 이벤트 제거"), FindFProperty<FProperty>(Flow->GetClass(), TEXT("OnPasswordRejected")));
	TestNull(TEXT("구형 참가 오류 조회 제거"), Flow->FindFunction(TEXT("GetLastJoinError")));
	TestNotNull(TEXT("정거장 UI의 일반 실패 이벤트 유지"), FindFProperty<FProperty>(Flow->GetClass(), TEXT("OnFlowFailed")));
	TestNotNull(TEXT("코드형 세션 완료 이벤트 유지"), FindFProperty<FProperty>(Session->GetClass(), TEXT("OnOperationCompleteDetailed")));
	TestNotNull(TEXT("코드형 흐름 실패 이벤트 유지"), FindFProperty<FProperty>(Flow->GetClass(), TEXT("OnFlowFailureDetailed")));
	TStrongObjectPtr<UPDSessionFailureTestReceiver> Receiver(NewObject<UPDSessionFailureTestReceiver>());
	Session->OnOperationCompleteDetailed.AddDynamic(Receiver.Get(), &UPDSessionFailureTestReceiver::HandleSession);
	Flow->OnFlowFailureDetailed.AddDynamic(Receiver.Get(), &UPDSessionFailureTestReceiver::HandleFlow);
	Flow->OnFlowFailed.AddDynamic(Receiver.Get(), &UPDSessionFailureTestReceiver::HandleLegacyFlow);
	Session->CreateSession(FPDSessionSettings());
	TestEqual(TEXT("생성 실패는 코드형 결과로 한 번 통지"), Receiver->SessionResults.Num(), 1);
	TestEqual(TEXT("하위 세션 실패가 일반 흐름 실패로 직접 발행되지 않음"), Receiver->LegacyErrors.Num(), 0);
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
	const int32 GeneralFailuresBeforeCreate = Receiver->LegacyErrors.Num();
	Session->HandleCreateComplete(NAME_GameSession, false);
	TestEqual(TEXT("일반 생성 실패의 OnFlowFailed 통지 유지"), Receiver->LegacyErrors.Num(), GeneralFailuresBeforeCreate + 1);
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
	const int32 ResultsBeforeSearch = Receiver->SessionResults.Num();
	Session->HandleFindComplete(true);
	TestEqual(TEXT("검색 결과 0개는 성공"), Session->GetLastOperationResult().Code, EPDSessionResultCode::Success);
	TestTrue(TEXT("빈 검색 목록 유지"), Session->GetLastOperationResult().Sessions.IsEmpty());
	TestEqual(TEXT("검색 완료는 코드형 결과로 한 번 통지"), Receiver->SessionResults.Num(), ResultsBeforeSearch + 1);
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
		const int32 GeneralFailuresBeforePassword = Receiver->LegacyErrors.Num();
		Flow->bJoinCleanupInProgress = true;
		Flow->HandleFailedJoinDestroyComplete(true, FString());
		TestEqual(TEXT("비밀번호 재입력 거절을 일반 실패로 중복 발행하지 않음"), Receiver->LegacyErrors.Num(), GeneralFailuresBeforePassword);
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

	/** @brief 실제 서버 검증의 다섯 번째 응답과 기존 복구 경로를 연결하며 60초를 실제로 기다리지 않습니다. */
	TStrongObjectPtr<UPDSessionSubsystem> PasswordSession(NewObject<UPDSessionSubsystem>(Instance.Get()));
	FPDSessionSettings ProtectedSettings;
	ProtectedSettings.Visibility = EPDSessionVisibility::PasswordProtected;
	const FString CorrectPassword = TEXT("Ab12");
	const FString SteamId = TEXT("PasswordAttemptOwner");
	FString PasswordError;
	PasswordSession->ConfigurePendingSessionAccess(ProtectedSettings, CorrectPassword);
	PasswordSession->bActiveSessionPasswordProtected = PasswordSession->bPendingSessionPasswordProtected;
	PasswordSession->ActivePasswordSalt = MoveTemp(PasswordSession->PendingPasswordSalt);
	PasswordSession->ActivePasswordVerifier = MoveTemp(PasswordSession->PendingPasswordVerifier);
	PasswordSession->ClearPendingSessionAccess();
	for (int32 Attempt = 1; Attempt <= 4; ++Attempt)
	{
		TestFalse(TEXT("1~4회 오답은 입장 거절"), PasswordSession->ValidateActiveSessionPassword(SteamId, TEXT("Wrong1"), PasswordError));
		TestEqual(TEXT("1~4회 실패는 오답 코드"), PDSessionAccess::ClassifyServerRejection(PasswordError), EPDSessionResultCode::PasswordIncorrect);
	}
	const FDateTime BeforeFifth = FDateTime::UtcNow();
	TestFalse(TEXT("다섯 번째 오답도 입장 거절"), PasswordSession->ValidateActiveSessionPassword(SteamId, TEXT("Wrong1"), PasswordError));
	const FDateTime AfterFifth = FDateTime::UtcNow();
	const FString FifthError = PasswordError;
	TestTrue(TEXT("다섯 번째부터 서버 시간 전달"), PDSessionAccess::TryGetPasswordRetrySeconds(FifthError, RemainingSeconds));
	TestEqual(TEXT("다섯 번째 제한은 60초"), RemainingSeconds, PDSessionAccess::PasswordRetryDelaySeconds);
	TestEqual(TEXT("다섯 번째부터 대기 코드 반환"), PDSessionAccess::ClassifyServerRejection(FifthError), EPDSessionResultCode::PasswordCooldown);
	const FDateTime RetryAllowedAt = PasswordSession->PasswordAttemptsBySteamId.FindChecked(SteamId).RetryAllowedAt;
	TestTrue(TEXT("제한은 다섯 번째 서버 처리 시각부터 60초"), RetryAllowedAt >= BeforeFifth + FTimespan::FromSeconds(60)
		&& RetryAllowedAt <= AfterFifth + FTimespan::FromSeconds(60));
	TestFalse(TEXT("대기 중 정답도 거절"), PasswordSession->ValidateActiveSessionPassword(SteamId, CorrectPassword, PasswordError));
	TestEqual(TEXT("대기 중 정답도 대기 코드"), PDSessionAccess::ClassifyServerRejection(PasswordError), EPDSessionResultCode::PasswordCooldown);
	TestFalse(TEXT("대기 중 반복 오답도 거절"), PasswordSession->ValidateActiveSessionPassword(SteamId, TEXT("Wrong1"), PasswordError));
	TestTrue(TEXT("대기 중 재시도는 종료 시각을 연장하지 않음"), PasswordSession->PasswordAttemptsBySteamId.FindChecked(SteamId).RetryAllowedAt == RetryAllowedAt);
	PasswordSession->PasswordAttemptsBySteamId.FindChecked(SteamId).RetryAllowedAt = FDateTime::UtcNow() + FTimespan::FromSeconds(19);
	TestFalse(TEXT("남은 대기 중 정답도 계속 거절"), PasswordSession->ValidateActiveSessionPassword(SteamId, CorrectPassword, PasswordError));
	TestTrue(TEXT("재시도 응답도 남은 시간 제공"), PDSessionAccess::TryGetPasswordRetrySeconds(PasswordError, RemainingSeconds));
	TestTrue(TEXT("재시도가 60초로 시간을 되돌리지 않음"), RemainingSeconds > 0.0 && RemainingSeconds <= 19.001);
	TestTrue(TEXT("다른 Steam ID의 정답은 허용"), PasswordSession->ValidateActiveSessionPassword(TEXT("OtherPasswordOwner"), CorrectPassword, PasswordError));
	TestTrue(TEXT("다른 ID의 성공으로 본인 제한은 해제되지 않음"), PasswordSession->PasswordAttemptsBySteamId.Contains(SteamId));
	TestFalse(TEXT("빈 Steam ID 거절"), PasswordSession->ValidateActiveSessionPassword(FString(), CorrectPassword, PasswordError));
	TestEqual(TEXT("빈 ID는 인증 코드 유지"), PDSessionAccess::ClassifyServerRejection(PasswordError), EPDSessionResultCode::IdentityRequired);

	Flow->BeginFlowRequest(EPDSessionOperation::Join);
	Flow->bHasPendingJoin = true;
	Flow->PendingJoin.Session.bRequiresPassword = true;
	Flow->BeginJoinRecovery(FifthError);
	TestEqual(TEXT("실제 다섯 번째 응답의 복구 원인 보존"), Flow->GetLastJoinFailure().Code, EPDSessionResultCode::PasswordCooldown);
	const int32 GeneralFailuresBeforeCooldown = Receiver->LegacyErrors.Num();
	Flow->bJoinCleanupInProgress = true;
	Flow->HandleFailedJoinDestroyComplete(true, FString());
	TestEqual(TEXT("다섯 번째 실패도 기존 재입력 상태로 복구"), Flow->GetFlowState(), EPDGameFlowState::AwaitingPassword);
	TestEqual(TEXT("UI용 새 결과에 다섯 번째 대기 코드 전달"), Receiver->FlowResults.Last().Code, EPDSessionResultCode::PasswordCooldown);
	TestTrue(TEXT("같은 코드형 알림에 남은 시간 포함"), Receiver->FlowResults.Last().PasswordRetryRemainingSeconds > 0.0
		&& Receiver->FlowResults.Last().PasswordRetryRemainingSeconds <= 60.0);
	const FGuid CooldownRequestId = Flow->GetActiveRequestId();
	TestTrue(TEXT("수신 요청 ID로 시간 조회"), Flow->GetPasswordRetryRemainingSeconds(CooldownRequestId, RemainingSeconds));
	const double InitialRemainingSeconds = RemainingSeconds;
	Flow->CapturePasswordRetryTime(FifthError);
	TestTrue(TEXT("중복 엔진 실패 수신 뒤 조회"), Flow->GetPasswordRetryRemainingSeconds(CooldownRequestId, RemainingSeconds));
	TestTrue(TEXT("중복 수신이 대기를 연장하지 않음"), RemainingSeconds <= InitialRemainingSeconds);
	Flow->PasswordRetryDeadlineSeconds -= 7.0;
	Flow->bJoinRecoveryActive = true;
	Flow->bJoinCleanupInProgress = true;
	Flow->HandleFailedJoinDestroyComplete(false, TEXT("cleanup retry"));
	TestTrue(TEXT("정리 실패 후에도 기존 대기 유지"), Flow->GetPasswordRetryRemainingSeconds(CooldownRequestId, RemainingSeconds));
	TestTrue(TEXT("정리 지연 차감"), RemainingSeconds <= InitialRemainingSeconds - 7.0);
	Flow->bPasswordReentryAfterCleanup = true;
	Flow->bJoinCleanupInProgress = true;
	Flow->HandleFailedJoinDestroyComplete(true, FString());
	TestTrue(TEXT("정리 재시도 성공 시 줄어든 시간을 통지"), Receiver->FlowResults.Last().PasswordRetryRemainingSeconds > 0.0
		&& Receiver->FlowResults.Last().PasswordRetryRemainingSeconds <= InitialRemainingSeconds - 7.0);
	TestEqual(TEXT("코드형 결과의 진단 설명 유지"), Receiver->FlowResults.Last().Error, FifthError);
	TestEqual(TEXT("내부 참가 실패 원문 유지"), Flow->LastJoinError, FifthError);
	TestEqual(TEXT("정리 실패만 일반 실패로 통지"), Receiver->LegacyErrors.Num(), GeneralFailuresBeforeCooldown + 1);
	TestFalse(TEXT("다른 요청의 시간 조회 거절"), Flow->GetPasswordRetryRemainingSeconds(FGuid::NewGuid(), RemainingSeconds));
	TestEqual(TEXT("잘못된 요청 조회는 -1"), RemainingSeconds, -1.0);
	Flow->PasswordRetryDeadlineSeconds = FPlatformTime::Seconds() - 1.0;
	TestTrue(TEXT("만료도 같은 요청에서 조회 가능"), Flow->GetPasswordRetryRemainingSeconds(CooldownRequestId, RemainingSeconds));
	TestEqual(TEXT("만료는 0초"), RemainingSeconds, 0.0);
	Flow->CancelPendingJoin();
	TestFalse(TEXT("취소 후 늦은 조회 거절"), Flow->GetPasswordRetryRemainingSeconds(CooldownRequestId, RemainingSeconds));
	Flow->bHasPendingJoin = true;
	Flow->PendingJoin.Session.bRequiresPassword = true;
	Flow->BeginFlowRequest(EPDSessionOperation::Join);
	TestFalse(TEXT("새 시도에 이전 시간 누출 없음"), Flow->GetPasswordRetryRemainingSeconds(Flow->GetActiveRequestId(), RemainingSeconds));
	Flow->BeginJoinRecovery(PDSessionAccess::PasswordCooldownError);
	Flow->bJoinCleanupInProgress = true;
	Flow->HandleFailedJoinDestroyComplete(true, FString());
	TestEqual(TEXT("구형 응답은 코드형 결과에서도 시간 불명"), Receiver->FlowResults.Last().PasswordRetryRemainingSeconds, -1.0);
	Flow->CancelPendingJoin();

	/** @brief 실제 서버 시계를 바꾸지 않고 이 시험 객체의 만료 시각만 과거로 설정합니다. */
	PasswordSession->PasswordAttemptsBySteamId.FindChecked(SteamId).RetryAllowedAt = FDateTime::UtcNow() - FTimespan::FromSeconds(1);
	TestFalse(TEXT("만료 후 첫 오답은 새 실패로 처리"), PasswordSession->ValidateActiveSessionPassword(SteamId, TEXT("Wrong1"), PasswordError));
	TestEqual(TEXT("만료 후 영구 차단 없이 오답 코드 반환"), PDSessionAccess::ClassifyServerRejection(PasswordError), EPDSessionResultCode::PasswordIncorrect);
	TestEqual(TEXT("만료 후 실패 횟수는 1부터"), PasswordSession->PasswordAttemptsBySteamId.FindChecked(SteamId).FailureCount, 1);
	TestTrue(TEXT("만료 후 정답 입장 허용"), PasswordSession->ValidateActiveSessionPassword(SteamId, CorrectPassword, PasswordError));
	TestTrue(TEXT("정답 성공 시 오류 설명 비움"), PasswordError.IsEmpty());
	TestFalse(TEXT("정답 성공 시 해당 ID 실패 기록 제거"), PasswordSession->PasswordAttemptsBySteamId.Contains(SteamId));
	return true;
}

#endif
