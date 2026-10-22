#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
struct FFrontEndLifecycleFixture
{
	UGameInstance* Instance;
	UWorld* World;
	UPDFrontEndViewModel* VM;
	FFrontEndLifecycleFixture()
	{
		Instance = NewObject<UGameInstance>(GEngine); Instance->AddToRoot(); Instance->InitializeStandalone();
		World = Instance->GetWorld();
		auto* Viewport = NewObject<UGameViewportClient>(GEngine); Instance->GetWorldContext()->GameViewport = Viewport;
		Viewport->Init(*Instance->GetWorldContext(), Instance, false);
		FString Error; auto* Player = Instance->CreateLocalPlayer(0, Error, false);
		VM = NewObject<UPDFrontEndViewModel>(); VM->AddToRoot(); VM->InitializeViewModel(Player);
		// UI 백엔드 완료 순서만 제어한다. 실제 프로필 파일이나 OSS 세션은 만들지 않는다.
		VM->OnNativeRequest.AddLambda([](const FPDFrontEndRequest&){});
	}
	~FFrontEndLifecycleFixture()
	{
		VM->DeinitializeViewModel(); VM->RemoveFromRoot(); Instance->Shutdown();
		GEngine->DestroyWorldContext(World); World->DestroyWorld(false); Instance->RemoveFromRoot();
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndTimeoutTest, "PADO.UI.FrontEnd.TimeoutOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDFrontEndTimeoutTest::RunTest(const FString&)
{
	FFrontEndLifecycleFixture Fixture; auto* VM = Fixture.VM;
	auto* Flow = VM->GameFlow.Get(); ON_SCOPE_EXIT { VM->GameFlow = Flow; };
	FPDFrontEndRequest Search; Search.Operation = EPDFrontEndOperation::QuerySessions;
	TestTrue(TEXT("Request starts"), VM->Request(Search));
	const auto Finished = VM->ArmedTimeout; const FTimerHandle FinishedHandle = VM->TimeoutHandle;
	TestTrue(TEXT("A real world timer is scheduled"), Fixture.World->GetTimerManager().TimerExists(FinishedHandle));
	VM->CompleteRequest(VM->PendingId, true, UPDFrontEndViewModel::Text(TEXT("Status.SearchComplete")), {}, {});
	const FString CompleteText = VM->StatusText.ToString(); VM->HandleTimeout(Finished);
	TestEqual(TEXT("Already queued timeout cannot overwrite successful completion"), VM->StatusText.ToString(), CompleteText);
	TestFalse(TEXT("Completion removes the world timer"), Fixture.World->GetTimerManager().TimerExists(FinishedHandle));

	VM->Request(Search); const auto FirstArm = VM->ArmedTimeout; const FGuid Current = VM->PendingId;
	VM->HandleTimeout(Finished);
	TestTrue(TEXT("Old request cannot expire a new request"), VM->bBusy && VM->PendingId == Current);
	VM->HandlePlayerControllerChanged(nullptr); const auto Rearmed = VM->ArmedTimeout;
	TestTrue(TEXT("Controller change re-arms the same request with a new timer generation"), Rearmed.RequestId == FirstArm.RequestId && Rearmed.Generation != FirstArm.Generation);
	VM->HandleTimeout(FirstArm); TestTrue(TEXT("Previous timer of the same request is ignored"), VM->bBusy);
	// 실제 TimerManager가 보관한 Delegate도 현재 요청만 만료시켜야 한다.
	++GFrameCounter; Fixture.World->GetTimerManager().Tick(0.f);
	++GFrameCounter; Fixture.World->GetTimerManager().Tick(21.f);
	TestFalse(TEXT("Current scheduled timer expires a real pending request"), VM->bBusy);
	TestEqual(TEXT("Current timeout is explained"), VM->StatusText.ToString(), UPDFrontEndViewModel::Text(TEXT("Status.Timeout")).ToString());
	TestFalse(TEXT("Completion after UI expiry is ignored"), VM->CompleteRequest(Current, true, FText::GetEmpty(), {}, {}));
	const FString TimeoutText = VM->StatusText.ToString(); VM->HandleTimeout(Rearmed);
	TestEqual(TEXT("Repeated expired callback is harmless"), VM->StatusText.ToString(), TimeoutText);

	VM->GameFlow = nullptr; VM->TrackedFlowRequestId = FGuid::NewGuid(); VM->BeginJoinRecoveryUi();
	const auto Recovery = VM->ArmedTimeout;
	VM->ShowJoinCleanupFailed(); VM->HandleTimeout(Recovery);
	TestTrue(TEXT("Completed cleanup failure cannot become a UI timeout"), VM->bJoinCleanupFailed && !VM->bBusy);
	VM->BeginJoinRecoveryUi(); const auto Retry = VM->ArmedTimeout; VM->HandleTimeout(Recovery);
	TestTrue(TEXT("Earlier timer cannot expire cleanup retry with the same core ID"), VM->bBusy && VM->ArmedTimeout.Generation == Retry.Generation);
	VM->HandleTimeout(Retry);
	TestTrue(TEXT("Current cleanup delay keeps waiting for the core result"), VM->bBusy && !VM->bJoinCleanupFailed);
	VM->EndJoinRecoveryUi(FText::GetEmpty()); VM->TrackedFlowRequestId.Invalidate();
	VM->GameFlow = Flow; VM->Request(Search); const auto BeforeTeardown = VM->ArmedTimeout;
	VM->DeinitializeViewModel(); VM->SetStatus(FText::GetEmpty()); VM->HandleTimeout(BeforeTeardown);
	TestTrue(TEXT("Teardown invalidates queued timeout callbacks"), VM->StatusText.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndMenuReturnTest, "PADO.UI.FrontEnd.MenuReturnPresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDFrontEndMenuReturnTest::RunTest(const FString&)
{
	FFrontEndLifecycleFixture Fixture; auto* VM = Fixture.VM; auto* Flow = VM->GameFlow.Get();
	auto* Settings = GetMutableDefault<UPDGameFlowSettings>(); const auto PreviousMenu = Settings->MainMenuMap;
	Settings->MainMenuMap = Fixture.World; ON_SCOPE_EXIT { Settings->MainMenuMap = PreviousMenu; };
	const auto State = [&](EPDGameFlowState Value){ Flow->OnFlowStateChanged.Broadcast(Value); };
	// 맵 이동은 하지 않고 같은 로컬 ViewModel에 왕복 상태 알림을 전달한다. 도착 판정은 실제 메뉴 월드 훅을 사용한다.
	for (const auto Value : {EPDGameFlowState::Station, EPDGameFlowState::TravelingToRaid, EPDGameFlowState::RaidActive,
		EPDGameFlowState::ReturningToStation, EPDGameFlowState::Station}) State(Value);
	VM->PendingId = VM->BackendRequestId = FGuid::NewGuid(); VM->PendingOperation = EPDFrontEndOperation::JoinSession;
	VM->TrackedFlowRequestId = FGuid::NewGuid(); VM->bBusy = true; VM->ArmTimeout(); const auto OldTimeout = VM->ArmedTimeout;
	VM->bAwaitingPassword = VM->bAwaitingProfile = VM->bPendingJoinReady = true;
	VM->PasswordRetryRequestId = VM->TrackedFlowRequestId; VM->PasswordRetryAllowedAt = FPlatformTime::Seconds() + 12.;
	VM->SetStatus(UPDFrontEndViewModel::Text(TEXT("Status.Timeout")));
	State(EPDGameFlowState::ClosingSession); State(EPDGameFlowState::ReturningToMainMenu); VM->HandleWorldChanged();
	TestTrue(TEXT("Successful menu arrival removes an old warning"), VM->StatusText.IsEmpty());
	TestTrue(TEXT("Ended session request and waits are cleared"), !VM->bBusy && !VM->PendingId.IsValid()
		&& !VM->BackendRequestId.IsValid() && !VM->TrackedFlowRequestId.IsValid() && !VM->bAwaitingPassword
		&& !VM->bAwaitingProfile && !VM->bPendingJoinReady && !VM->bJoinCleanupFailed && VM->GetPasswordRetrySeconds() == 0);
	VM->HandleTimeout(OldTimeout); TestTrue(TEXT("Old callback after menu arrival cannot bring the warning back"), VM->StatusText.IsEmpty());

	const auto Fail = [&](EPDSessionOperation Operation, EPDSessionResultCode Code)
	{
		VM->TrackedFlowRequestId = FGuid::NewGuid(); VM->TrackedFlowOperation = Operation;
		FPDSessionOperationResult Result; Result.RequestId = VM->TrackedFlowRequestId; Result.Operation = Operation; Result.Code = Code;
		Flow->OnFlowFailureDetailed.Broadcast(Result);
	};
	Fail(EPDSessionOperation::Join, EPDSessionResultCode::SessionFull); const FString JoinError = VM->StatusText.ToString();
	State(EPDGameFlowState::MainMenu); VM->HandleWorldChanged();
	TestEqual(TEXT("Search or join return to MainMenu does not clear the error"), VM->StatusText.ToString(), JoinError);
	State(EPDGameFlowState::ReturningToMainMenu); VM->HandleWorldChanged();
	TestEqual(TEXT("Actual map arrival also preserves a presented join failure"), VM->StatusText.ToString(), JoinError);
	State(EPDGameFlowState::Station); Fail(EPDSessionOperation::Connection, EPDSessionResultCode::ConnectionLost);
	const FString ConnectionError = VM->StatusText.ToString();
	State(EPDGameFlowState::ReturningToMainMenu); VM->HandleWorldChanged();
	TestEqual(TEXT("Connection failure survives automatic menu return"), VM->StatusText.ToString(), ConnectionError);
	Fail(EPDSessionOperation::Connection, EPDSessionResultCode::ConnectionTimeout);
	State(EPDGameFlowState::ReturningToMainMenu); VM->HandleWorldChanged();
	TestEqual(TEXT("An actual network timeout keeps the same text that a stale UI warning would have used"),
		VM->StatusText.ToString(), UPDFrontEndViewModel::Text(TEXT("Status.Timeout")).ToString());
	Fail(EPDSessionOperation::ReturnToMenu, EPDSessionResultCode::TravelFailed); const FString TravelError = VM->StatusText.ToString();
	State(EPDGameFlowState::ReturningToMainMenu); VM->HandleWorldChanged();
	TestEqual(TEXT("Menu travel failure remains visible"), VM->StatusText.ToString(), TravelError);

	State(EPDGameFlowState::Station); State(EPDGameFlowState::ReturningToMainMenu);
	FPDFrontEndRequest Profile; Profile.Operation = EPDFrontEndOperation::QuerySlots; VM->Request(Profile);
	const auto ProfileTimer = VM->ArmedTimeout; const FGuid ProfileId = VM->PendingId;
	VM->HandleWorldChanged();
	TestTrue(TEXT("New menu profile request retains its ID, busy state and timer"), VM->bBusy && VM->PendingId == ProfileId
		&& VM->ArmedTimeout.Generation == ProfileTimer.Generation);
	TestEqual(TEXT("New profile status is not erased"), VM->StatusText.ToString(), UPDFrontEndViewModel::Text(TEXT("Status.Working")).ToString());
	VM->CompleteRequest(ProfileId, true, FText::GetEmpty(), {}, {});
	State(EPDGameFlowState::ReturningToMainMenu); FPDFrontEndRequest Search; Search.Operation = EPDFrontEndOperation::QuerySessions;
	VM->Request(Search); const auto NewSearchTimer = VM->ArmedTimeout;
	VM->HandleWorldChanged();
	TestTrue(TEXT("New search after menu arrival is not cancelled by old session cleanup"), VM->bBusy && VM->ArmedTimeout.Generation == NewSearchTimer.Generation);
	VM->CompleteRequest(VM->PendingId, true, UPDFrontEndViewModel::Text(TEXT("Status.SearchComplete")), {}, {});
	VM->HandleWorldChanged();
	TestEqual(TEXT("Repeated world notifications never clear a new search result"), VM->StatusText.ToString(), UPDFrontEndViewModel::Text(TEXT("Status.SearchComplete")).ToString());
	return true;
}
#endif
