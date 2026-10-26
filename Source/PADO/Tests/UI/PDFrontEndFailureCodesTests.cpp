#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Session/PDSessionAccess.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndFailureCodesTest, "PADO.UI.FrontEnd.FailureCodes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFrontEndFailureCodesTest::RunTest(const FString&)
{
	auto* Instance = NewObject<UGameInstance>(GEngine); Instance->AddToRoot(); Instance->InitializeStandalone();
	auto* World = Instance->GetWorld();
	auto* Viewport = NewObject<UGameViewportClient>(GEngine); Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	FString Error; auto* Player = Instance->CreateLocalPlayer(0, Error, false);
	auto* VM = NewObject<UPDFrontEndViewModel>(); VM->AddToRoot(); VM->InitializeViewModel(Player);
	auto* Flow = Instance->GetSubsystem<UPDGameFlowSubsystem>();
	ON_SCOPE_EXIT { VM->GameFlow = Flow; VM->DeinitializeViewModel(); VM->RemoveFromRoot(); Instance->Shutdown();
		GEngine->DestroyWorldContext(World); World->DestroyWorld(false); Instance->RemoveFromRoot(); };
	if (!TestNotNull(TEXT("Local GameFlow"), Flow)) return false;
	const auto Key = [](const TCHAR* Name) { return UPDFrontEndViewModel::Text(Name).ToString(); };
	const auto Begin = [&](EPDSessionOperation Operation, EPDFrontEndOperation UI = EPDFrontEndOperation::JoinSession)
	{
		VM->ResetPasswordRetryWait(); VM->bJoinRecoveryUi = false; VM->bJoinCleanupFailed = false; VM->bAwaitingPassword = false;
		VM->PendingId = VM->BackendRequestId = FGuid::NewGuid(); VM->PendingOperation = VM->BackendOperation = UI;
		VM->TrackedFlowRequestId = FGuid::NewGuid(); VM->TrackedFlowOperation = Operation; VM->bBusy = true;
		FPDSessionOperationResult Result; Result.RequestId = VM->TrackedFlowRequestId; Result.Operation = Operation;
		Result.Code = EPDSessionResultCode::SessionFull;
		Result.Error = TEXT("incorrect full Too many 4-16 steam.example?PDPassword=[REDACTED]");
		return Result;
	};

	// 원래 오류 문장과 정반대의 코드를 보내도 코드만으로 문구를 고른다.
	for (const auto& Mapping : TArray<TPair<EPDSessionResultCode, const TCHAR*>>{
		{EPDSessionResultCode::PasswordFormatInvalid,TEXT("Status.PasswordFormat")},
		{EPDSessionResultCode::PasswordIncorrect,TEXT("Status.PasswordIncorrect")},
		{EPDSessionResultCode::PasswordCooldown,TEXT("Status.PasswordRetry")},
		{EPDSessionResultCode::SessionFull,TEXT("Status.SessionFull")},
		{EPDSessionResultCode::JoinClosed,TEXT("Status.JoinClosed")},
		{EPDSessionResultCode::SessionUnavailable,TEXT("Status.SessionExpired")},
		{EPDSessionResultCode::OperationInProgress,TEXT("Status.SessionBusy")},
		{EPDSessionResultCode::ServiceUnavailable,TEXT("Status.SessionUnavailable")},
		{EPDSessionResultCode::LocalPlayerUnavailable,TEXT("Status.BackendUnavailable")},
		{EPDSessionResultCode::ProfileNotReady,TEXT("Status.ProfileNotReady")},
		{EPDSessionResultCode::InvalidMapConfiguration,TEXT("Status.SessionFailed")},
		{EPDSessionResultCode::TravelFailed,TEXT("Status.SessionFailed")},
		{EPDSessionResultCode::ConnectionTimeout,TEXT("Status.Timeout")},
		{EPDSessionResultCode::ConnectionLost,TEXT("Status.SessionFailed")},
		{EPDSessionResultCode::NetworkFailed,TEXT("Status.SessionFailed")},
		{EPDSessionResultCode::UnknownFailure,TEXT("Status.SessionFailed")}})
	{
		auto Result = Begin(EPDSessionOperation::Join); Result.Code = Mapping.Key;
		Flow->OnFlowFailureDetailed.Broadcast(Result);
		TestEqual(TEXT("Result code selects localized text independent of Error"), VM->StatusText.ToString(), Key(Mapping.Value));
		TestFalse(TEXT("Matched failure completes the UI request"), VM->bBusy);
	}

	// 구형 알림·다른 요청·프로필 작업 결과와 섞이지 않는다.
	auto Result = Begin(EPDSessionOperation::Join);
	VM->SetStatus(UPDFrontEndViewModel::Text(TEXT("Status.Working")));
	Flow->OnFlowFailed.Broadcast(TEXT("The session is full."));
	TestTrue(TEXT("Legacy errors never complete a new subscriber request"), VM->bBusy);
	TestEqual(TEXT("Legacy errors do not duplicate display"), VM->StatusText.ToString(), Key(TEXT("Status.Working")));
	auto Stale = Result; Stale.RequestId = FGuid::NewGuid(); Flow->OnFlowFailureDetailed.Broadcast(Stale);
	TestTrue(TEXT("Unrelated request does not finish pending UI"), VM->bBusy);
	Stale = Result; Stale.Operation = EPDSessionOperation::Search; Flow->OnFlowFailureDetailed.Broadcast(Stale);
	TestTrue(TEXT("Wrong operation is ignored even with a matching ID"), VM->bBusy);
	VM->BackendOperation = EPDFrontEndOperation::QuerySessions; Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestTrue(TEXT("Previous join cannot finish a new search button request"), VM->bBusy);
	VM->BackendOperation = EPDFrontEndOperation::JoinSession;
	VM->PendingProfileRequestId = 42; Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestTrue(TEXT("Session errors never complete an in-flight profile operation"), VM->bBusy);
	VM->PendingProfileRequestId = 0; Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestFalse(TEXT("Matching detailed result completes once"), VM->bBusy);
	VM->SetStatus(UPDFrontEndViewModel::Text(TEXT("Status.Working"))); Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestEqual(TEXT("Completed request cannot replay a late failure"), VM->StatusText.ToString(), Key(TEXT("Status.Working")));

	// 실제 코어의 즉시 거절은 진행 중 ID와 다르지만 제출 중인 UI 요청에는 반영한다.
	Result = Begin(EPDSessionOperation::Join);
	const FGuid Active = Flow->GetActiveRequestId();
	VM->SubmitFlowRequest(EPDSessionOperation::Join, [&]{ Flow->SubmitPendingJoinPassword(TEXT("Ab12")); });
	TestFalse(TEXT("Immediate rejection releases the requesting UI"), VM->bBusy);
	TestEqual(TEXT("Immediate rejection has its own ID"), Flow->GetLastFlowFailure().RequestId == Active, false);
	TestEqual(TEXT("Immediate rejection preserves core active ID"), Flow->GetActiveRequestId(), Active);
	TestEqual(TEXT("Immediate rejection shows its result code"), VM->StatusText.ToString(), Key(TEXT("Status.SessionFailed")));

	// 검색 완료 콜백은 목록, 실패 알림은 코드형 수신부에서 한 번만 처리한다.
	Result = Begin(EPDSessionOperation::Search, EPDFrontEndOperation::QuerySessions); Result.Code = EPDSessionResultCode::SearchFailed;
	Flow->OnSessionSearchComplete.Broadcast(false, {}); TestTrue(TEXT("Search waits for its detailed failure"), VM->bBusy);
	Flow->OnFlowFailureDetailed.Broadcast(Result); TestFalse(TEXT("Detailed search failure releases busy"), VM->bBusy);
	TestEqual(TEXT("Search failure is localized"), VM->StatusText.ToString(), Key(TEXT("Status.SearchFailed")));
	Result = Begin(EPDSessionOperation::Search, EPDFrontEndOperation::QuerySessions);
	Flow->OnSessionSearchComplete.Broadcast(true, {});
	TestTrue(TEXT("Empty search is successful data"), !VM->bBusy && VM->bSessionsKnown && VM->Sessions.IsEmpty());

	// 코어의 현재 시간 조회부터 기존 UI 타이머까지 실제 수신 경로를 연결한다.
	Result = Begin(EPDSessionOperation::Join);
	Flow->BeginFlowRequest(EPDSessionOperation::Join);
	Result.RequestId = VM->TrackedFlowRequestId = Flow->GetActiveRequestId();
	Result.Code = EPDSessionResultCode::PasswordCooldown;
	Flow->bHasPendingJoin = true;
	Flow->PendingJoin.Session.bRequiresPassword = true;
	Flow->FlowState = EPDGameFlowState::AwaitingPassword;
	Flow->CapturePasswordRetryTime(PDSessionAccess::MakePasswordCooldownError(20.));
	// 정리에 소비한 시간이 있고 결과 사본은 오래된 값이어도 현재 조회를 사용한다.
	Flow->PasswordRetryDeadlineSeconds -= 7.;
	Result.PasswordRetryRemainingSeconds = 60.;
	Flow->OnPasswordRequired.Broadcast(Flow->PendingJoin);
	Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestTrue(TEXT("Core remaining time reaches the existing UI countdown"), VM->GetPasswordRetrySeconds() > 0 && VM->GetPasswordRetrySeconds() <= 13);
	TestTrue(TEXT("Existing one-second timer is scheduled"), World->GetTimerManager().TimerExists(VM->PasswordRetryHandle));
	const double FirstDeadline = VM->PasswordRetryAllowedAt.GetValue();
	Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestTrue(TEXT("Duplicate result never restarts a full wait"), VM->PasswordRetryAllowedAt.GetValue() <= FirstDeadline + 0.01);
	Flow->PasswordRetryDeadlineSeconds = FPlatformTime::Seconds() - 1.;
	Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestEqual(TEXT("Expired core time releases the UI countdown"), VM->GetPasswordRetrySeconds(), 0);
	TestFalse(TEXT("Expiry removes the UI timer"), World->GetTimerManager().TimerExists(VM->PasswordRetryHandle));
	Flow->PasswordRetryRequestId.Invalidate();
	Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestEqual(TEXT("Failed current lookup never falls back to the stale result time"), VM->GetPasswordRetrySeconds(), -1);
	VM->CancelPendingJoin();
	Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestEqual(TEXT("Cancelled request ignores late timed result"), VM->GetPasswordRetrySeconds(), 0);
	Flow->FlowState = EPDGameFlowState::MainMenu;

	// 같은 참가 ID의 정리 실패·재시도·비밀번호 재입력은 서로 다른 단계다.
	// 이후는 코어 상태를 조작하지 않고 상태/결과 알림 순서를 UI 수신부에 재현한다.
	VM->GameFlow = nullptr;
	Result = Begin(EPDSessionOperation::Join);
	Flow->OnFlowStateChanged.Broadcast(EPDGameFlowState::RecoveringJoin);
	VM->HandleTimeout(VM->ArmedTimeout);
	TestTrue(TEXT("UI timeout never invents a core cleanup failure"), VM->bBusy && !VM->bJoinCleanupFailed);
	Result.Operation = EPDSessionOperation::JoinCleanup; Result.Code = EPDSessionResultCode::JoinCleanupFailed;
	Result.OriginalCode = EPDSessionResultCode::PasswordIncorrect; Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestTrue(TEXT("Cleanup failure allows cleanup retry rather than another join"), VM->bJoinCleanupFailed && !VM->bBusy && !VM->bAwaitingPassword);
	TestTrue(TEXT("Cleanup failure retains original cause and recovery message"),
		VM->StatusText.ToString().Contains(Key(TEXT("Status.PasswordIncorrect"))) && VM->StatusText.ToString().Contains(Key(TEXT("Status.JoinCleanupFailed"))));
	VM->BeginJoinRecoveryUi(); Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestTrue(TEXT("Repeated cleanup failure with the same ID is not discarded"), VM->bJoinCleanupFailed);
	Flow->OnPasswordRequired.Broadcast(FPDPendingJoin());
	Result.Operation = EPDSessionOperation::Join; Result.Code = EPDSessionResultCode::PasswordCooldown;
	Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestTrue(TEXT("Only core password-required opens re-entry"), VM->bAwaitingPassword && !VM->bJoinCleanupFailed && !VM->bBusy);
	TestEqual(TEXT("Cooldown without timing has no invented countdown"), VM->GetPasswordRetrySeconds(), -1);
	TestEqual(TEXT("Unknown duration uses existing wait text"), VM->StatusText.ToString(), Key(TEXT("Status.PasswordRetry")));
	VM->ApplyPasswordRetryTime(FGuid::NewGuid(), 60.); TestEqual(TEXT("Another attempt cannot set cooldown"), VM->GetPasswordRetrySeconds(), -1);
	VM->ApplyPasswordRetryTime(Result.RequestId, 12.);
	TestTrue(TEXT("Future authoritative remaining-time input is supported"), VM->GetPasswordRetrySeconds() > 0 && VM->GetPasswordRetrySeconds() <= 12);
	VM->ApplyPasswordRetryTime(Result.RequestId, TOptional<double>());
	TestEqual(TEXT("Missing time data returns to an unknown duration"), VM->GetPasswordRetrySeconds(), -1);
	VM->ApplyPasswordRetryTime(Result.RequestId, 0.); TestEqual(TEXT("Authoritative expiry releases countdown"), VM->GetPasswordRetrySeconds(), 0);
	Flow->OnFlowFailureDetailed.Broadcast(Result); VM->CancelPendingJoin();
	TestEqual(TEXT("Cancellation clears cooldown"), VM->GetPasswordRetrySeconds(), 0);
	VM->ApplyPasswordRetryTime(Result.RequestId, 60.); TestEqual(TEXT("Late time after cancellation is ignored"), VM->GetPasswordRetrySeconds(), 0);
	VM->BeginJoinRecoveryUi(); VM->bJoinCancelRequested = true;
	Flow->OnFlowStateChanged.Broadcast(EPDGameFlowState::MainMenu);
	TestTrue(TEXT("Cleanup cancellation returns to idle without password re-entry"), !VM->bBusy && !VM->bAwaitingPassword);
	TestEqual(TEXT("Cancellation is not presented as failure"), VM->StatusText.ToString(), Key(TEXT("Status.JoinCancelled")));

	VM->GameFlow = Flow; VM->DeinitializeViewModel(); VM->SetStatus(UPDFrontEndViewModel::Text(TEXT("Status.Working")));
	Flow->OnFlowFailureDetailed.Broadcast(Result);
	TestEqual(TEXT("Teardown removes detailed subscription"), VM->StatusText.ToString(), Key(TEXT("Status.Working")));
	return true;
}
#endif
