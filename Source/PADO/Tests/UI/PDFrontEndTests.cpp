#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/Struct/PDProfileSlotInfo.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "UI/FrontEnd/PDFrontEndWidget.h"
#include "Tests/PDTestWorldUtils.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "UObject/UnrealType.h"
#include "Slate/WidgetRenderer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Serialization/BufferArchive.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "Components/EditableTextBox.h"
#include "Components/VerticalBox.h"
#include "CommonTextBlock.h"
#include "UI/Common/PDButtonBase.h"

namespace
{
	struct FSessionBridgeTestContext
	{
		UGameInstance* Instance = nullptr;
		UPDFrontEndViewModel* ViewModel = nullptr;
		FAutomationTestBase* Test = nullptr;
		double StartedAt = 0;
		TSoftObjectPtr<UWorld> PreviousMenu;
		void Cleanup()
		{
			GetMutableDefault<UPDGameFlowSettings>()->MainMenuMap = PreviousMenu;
			ViewModel->DeinitializeViewModel();
			ViewModel->RemoveFromRoot();
			UWorld* World = Instance->GetWorld();
			Instance->Shutdown();
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			Instance->RemoveFromRoot();
		}
	};
}

/** 슬롯 작업은 코어가 다음 틱 이후 완료를 알린다. 끝나면 이어서 확인한다. */
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWaitForPDFrontEndIdle, TSharedPtr<FSessionBridgeTestContext>, Context, TFunction<void()>, Then);
bool FWaitForPDFrontEndIdle::Update()
{
	if (Context->ViewModel->bBusy && FPlatformTime::Seconds() - Context->StartedAt < 12.0) return false;
	Then();
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FWaitForPDSessionSearch, TSharedPtr<FSessionBridgeTestContext>, Context);
bool FWaitForPDSessionSearch::Update()
{
	if (Context->ViewModel->bBusy && FPlatformTime::Seconds() - Context->StartedAt < 12.0) return false;
	Context->Test->TestFalse(TEXT("Actual session search completion releases the UI"), Context->ViewModel->bBusy);
	const FString Status = Context->ViewModel->StatusText.ToString();
	const auto Failure = Context->Instance->GetSubsystem<UPDGameFlowSubsystem>()->GetLastFlowFailure();
	Context->Test->TestTrue(TEXT("Search completion or failure uses localized text"),
		Status == UPDFrontEndViewModel::Text(TEXT("Status.SearchComplete")).ToString() ||
		(Failure.Code == EPDSessionResultCode::SearchFailed && Status == UPDFrontEndViewModel::Text(TEXT("Status.SearchFailed")).ToString()) ||
		(Failure.Code == EPDSessionResultCode::LocalPlayerUnavailable && Status == UPDFrontEndViewModel::Text(TEXT("Status.BackendUnavailable")).ToString()) ||
		(Failure.Code == EPDSessionResultCode::ServiceUnavailable && Status == UPDFrontEndViewModel::Text(TEXT("Status.SessionUnavailable")).ToString()));
	Context->Cleanup();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndSessionBridgeTest, "PADO.UI.FrontEnd.SessionBridge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFrontEndSessionBridgeTest::RunTest(const FString&)
{
	// Run with the Null online provider: exercises real GameFlow/Session events without Steam accounts or travel.
	auto Context = MakeShared<FSessionBridgeTestContext>();
	Context->Test = this;
	Context->Instance = NewObject<UGameInstance>(GEngine);
	Context->Instance->AddToRoot();
	Context->Instance->InitializeStandalone();
	Context->PreviousMenu = GetDefault<UPDGameFlowSettings>()->MainMenuMap;
	GetMutableDefault<UPDGameFlowSettings>()->MainMenuMap = Context->Instance->GetWorld();
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Context->Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Context->Instance->GetWorldContext(), Context->Instance, false);
	FString Error;
	ULocalPlayer* Player = Context->Instance->CreateLocalPlayer(0, Error, false);
	Context->ViewModel = NewObject<UPDFrontEndViewModel>();
	Context->ViewModel->AddToRoot();
	Context->ViewModel->InitializeViewModel(Player);
	TestFalse(TEXT("Session creation requires a selected ready profile"), Context->ViewModel->bCanCreateSession);
	TestTrue(TEXT("Password access is wired to the real game flow"), Context->ViewModel->bSupportsFriendsPassword);
	FPDFrontEndRequest Request;
	Request.Operation = EPDFrontEndOperation::QuerySlots;
	Context->StartedAt = FPlatformTime::Seconds();
	TestTrue(TEXT("UI dispatches to the core slot query"), Context->ViewModel->Request(Request));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForPDFrontEndIdle(Context, [Context]()
	{
		FAutomationTestBase* Test = Context->Test;
		UPDFrontEndViewModel* ViewModel = Context->ViewModel;
		Test->TestFalse(TEXT("Slot query completes and releases the UI"), ViewModel->bBusy);
		// 코어 슬롯 조회로 세 슬롯을 모두 알려 준다. 실제 저장 파일 유무는 개발 PC마다 다르다.
		// 시험용 게임 인스턴스는 다음 틱에 로컬 플레이어가 사라져 코어가 계정을 확인하지 못할 수 있다. 그때는 계정 안내를 보여야 한다.
		if (ViewModel->bSlotsKnown)
		{
			Test->TestEqual(TEXT("Every planned slot is listed"), ViewModel->Slots.Num(), UPDFrontEndViewModel::MaxSlots);
		}
		else
		{
			const FString Status = ViewModel->StatusText.ToString();
			Test->AddInfo(TEXT("Slot query ended with an account result in the test game instance."));
			Test->TestTrue(TEXT("Account problem is explained instead of hanging"),
				Status == UPDFrontEndViewModel::Text(TEXT("Status.ProfileAccountUnavailable")).ToString() ||
				Status == UPDFrontEndViewModel::Text(TEXT("Status.ProfileAccountChanged")).ToString());
		}
		// 범위 밖 삭제는 코어가 바로 거절한다. 개발 PC의 실제 파일은 지우지 않는다.
		FPDFrontEndRequest Delete;
		Delete.Operation = EPDFrontEndOperation::DeleteSlot;
		Delete.SlotIndex = UPDFrontEndViewModel::MaxSlots;
		ViewModel->Request(Delete);
		Test->TestFalse(TEXT("Rejected delete releases the UI"), ViewModel->bBusy);
		Test->TestEqual(TEXT("Rejected delete is reported"), ViewModel->StatusText.ToString(),
			UPDFrontEndViewModel::Text(TEXT("Status.ProfileDeleteFailed")).ToString());
		FPDFrontEndRequest Start;
		Start.Operation = EPDFrontEndOperation::StartGame;
		ViewModel->Request(Start);
		Test->TestEqual(TEXT("Unselected profile blocks creation before room validation"), ViewModel->StatusText.ToString(),
			UPDFrontEndViewModel::Text(TEXT("Status.ProfileNotReady")).ToString());
		FPDFrontEndRequest Search;
		Search.Operation = EPDFrontEndOperation::QuerySessions;
		Context->StartedAt = FPlatformTime::Seconds();
		Test->TestTrue(TEXT("UI dispatches to the actual session search API"), ViewModel->Request(Search));
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForPDSessionSearch(Context));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndSessionErrorTest, "PADO.UI.FrontEnd.SessionErrors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDFrontEndSessionErrorTest::RunTest(const FString&)
{
	TestEqual(TEXT("Server password rejection is translated"), UPDFrontEndViewModel::SessionResultText(EPDSessionResultCode::PasswordIncorrect).ToString(),
		UPDFrontEndViewModel::Text(TEXT("Status.PasswordIncorrect")).ToString());
	TestEqual(TEXT("Server admission closure is translated"), UPDFrontEndViewModel::SessionResultText(EPDSessionResultCode::JoinClosed).ToString(),
		UPDFrontEndViewModel::Text(TEXT("Status.JoinClosed")).ToString());
	TestEqual(TEXT("Unknown errors do not expose raw connection URLs or passwords"), UPDFrontEndViewModel::SessionResultText(EPDSessionResultCode::UnknownFailure).ToString(),
		UPDFrontEndViewModel::Text(TEXT("Status.SessionFailed")).ToString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndRequestTest, "PADO.UI.FrontEnd.RequestLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFrontEndRequestTest::RunTest(const FString&)
{
	auto* VM=NewObject<UPDFrontEndViewModel>();
	FPDFrontEndRequest Query; Query.Operation=EPDFrontEndOperation::QuerySlots;
	TestFalse(TEXT("Missing backend cannot succeed"),VM->Request(Query));
	TestFalse(TEXT("Unknown slots are not empty saves"),VM->bSlotsKnown);
	FGuid Id;
	VM->OnNativeRequest.AddLambda([&Id](const FPDFrontEndRequest& Request){Id=Request.RequestId;});
	TestTrue(TEXT("Query dispatched"),VM->Request(Query));
	TestFalse(TEXT("Duplicate action rejected while pending"),VM->Request(Query));
	TestFalse(TEXT("Stale response ignored"),VM->CompleteRequest(FGuid::NewGuid(),true,FText::GetEmpty(),{},{}));
	TestTrue(TEXT("Still pending after stale response"),VM->bBusy);
	FPDFrontEndSlot Entry;Entry.SlotIndex=1;Entry.bOccupied=true;
	TestTrue(TEXT("Matched snapshot accepted"),VM->CompleteRequest(Id,true,FText::GetEmpty(),{Entry},{}));
	TestTrue(TEXT("Slots now known"),VM->bSlotsKnown);
	FPDFrontEndRequest Delete;Delete.Operation=EPDFrontEndOperation::DeleteSlot;Delete.SlotIndex=1;
	VM->Request(Delete);
	VM->CompleteRequest(Id,false,FText::GetEmpty(),{},{});
	TestEqual(TEXT("Failed delete preserves existing slot"),VM->Slots.Num(),1);
	TestTrue(TEXT("Existing slot still occupied"),VM->Slots[0].bOccupied);
	VM->Request(Query);
	TestFalse(TEXT("Duplicate slot indices rejected"),VM->CompleteRequest(Id,true,FText::GetEmpty(),{Entry,Entry},{}));
	TestEqual(TEXT("Malformed snapshot preserves data"),VM->Slots.Num(),1);
	FPDFrontEndRequest Friends;Friends.Operation=EPDFrontEndOperation::StartGame;Friends.bFriendsOnly=true;
	TestFalse(TEXT("Friends access cannot be claimed before backend capability"),VM->Request(Friends));
	VM->DeinitializeViewModel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndProfileRulesTest, "PADO.UI.FrontEnd.ProfileRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFrontEndProfileRulesTest::RunTest(const FString&)
{
	// 기획의 비밀번호 형식: 영문 대소문자와 숫자 4~16자.
	TestTrue(TEXT("4 characters allowed"), UPDFrontEndViewModel::IsValidPasswordFormat(TEXT("Ab12")));
	TestTrue(TEXT("16 characters allowed"), UPDFrontEndViewModel::IsValidPasswordFormat(TEXT("Abcdefgh12345678")));
	TestFalse(TEXT("3 characters rejected"), UPDFrontEndViewModel::IsValidPasswordFormat(TEXT("Ab1")));
	TestFalse(TEXT("17 characters rejected"), UPDFrontEndViewModel::IsValidPasswordFormat(TEXT("Abcdefgh123456789")));
	TestFalse(TEXT("Spaces rejected"), UPDFrontEndViewModel::IsValidPasswordFormat(TEXT("Ab 12")));
	TestFalse(TEXT("Korean rejected"), UPDFrontEndViewModel::IsValidPasswordFormat(TEXT("비밀번호1")));
	TestFalse(TEXT("Symbols rejected"), UPDFrontEndViewModel::IsValidPasswordFormat(TEXT("Ab12!")));

	// 계정과 파일 이름은 코어가 정한다. 화면은 코어 슬롯 정보를 그대로 줄로 바꾼다.
	FPDProfileSlotInfo Info;
	Info.SlotIndex = 1;
	Info.bExists = true;
	Info.Code = EPDProfileResultCode::UnsupportedVersion;
	Info.LastSavedAtUtc = FDateTime(2026, 10, 20, 5, 0, 0);
	FPDFrontEndSlot Row = UPDFrontEndViewModel::MakeSlotRow(Info);
	TestTrue(TEXT("Unreadable file still occupies the slot"), Row.bOccupied && !Row.bReadable);
	TestTrue(TEXT("Unreadable slots do not show a saved timestamp"), Row.LastSavedAtUtc == FDateTime::MinValue());
	TestEqual(TEXT("Unreadable reason is shown"), Row.Description.ToString(), UPDFrontEndViewModel::Text(TEXT("Status.ProfileUnsupported")).ToString());
	Info.Code = EPDProfileResultCode::Success;
	Info.bHasUnfinishedRaid = true;
	Row = UPDFrontEndViewModel::MakeSlotRow(Info);
	TestTrue(TEXT("Readable slot warns about an unfinished raid"), Row.bReadable && Row.bHasUnfinishedRaid);
	TestTrue(TEXT("Readable slot keeps the successful file timestamp"), Row.LastSavedAtUtc == Info.LastSavedAtUtc);
	TestEqual(TEXT("Unfinished raid warning text"), Row.Description.ToString(), UPDFrontEndViewModel::Text(TEXT("Slots.UnfinishedRaid")).ToString());
	Info = FPDProfileSlotInfo();
	Info.SlotIndex = 2;
	Row = UPDFrontEndViewModel::MakeSlotRow(Info);
	TestTrue(TEXT("Missing file is an empty slot"), !Row.bOccupied && Row.bReadable && Row.Description.IsEmpty());
	TestEqual(TEXT("Steam login is required"), UPDFrontEndViewModel::ProfileResultText(EPDProfileResultCode::NotLoggedIn, TEXT("Status.ProfileLoadFailed")).ToString(),
		UPDFrontEndViewModel::Text(TEXT("Status.ProfileNotLoggedIn")).ToString());
	TestEqual(TEXT("Unmapped codes use the fallback"), UPDFrontEndViewModel::ProfileResultText(EPDProfileResultCode::ShuttingDown, TEXT("Status.ProfileLoadFailed")).ToString(),
		UPDFrontEndViewModel::Text(TEXT("Status.ProfileLoadFailed")).ToString());

	// 비밀번호 형식이 틀리면 서버로 보내지 않는다.
	auto* VM = NewObject<UPDFrontEndViewModel>();
	VM->OnNativeRequest.AddLambda([](const FPDFrontEndRequest&) {});
	VM->bSupportsFriendsPassword = true;
	FPDFrontEndRequest Create; Create.Operation = EPDFrontEndOperation::StartGame; Create.bFriendsOnly = true; Create.RoomName = TEXT("Room"); Create.Password = TEXT("한글비번");
	TestFalse(TEXT("Malformed password is not sent"), VM->Request(Create));
	TestEqual(TEXT("Format rule is shown"), VM->StatusText.ToString(), UPDFrontEndViewModel::Text(TEXT("Status.PasswordFormat")).ToString());
	TestEqual(TEXT("No retry wait before a lockout"), VM->GetPasswordRetrySeconds(), 0);
	VM->DeinitializeViewModel();
	return true;
}

namespace
{
	template <typename TParams>
	void CallFrontEndHandler(UPDFrontEndViewModel* VM, const TCHAR* Name, TParams Params)
	{
		if (UFunction* Function = VM->FindFunction(Name)) VM->ProcessEvent(Function, &Params);
	}
	struct FFlowStateParams { EPDGameFlowState State; };
	struct FFailureParams { FPDSessionOperationResult Result; };
	struct FPendingJoinParams { FPDPendingJoin Join; };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndJoinRecoveryTest, "PADO.UI.FrontEnd.JoinRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFrontEndJoinRecoveryTest::RunTest(const FString&)
{
	auto Status = [](const UPDFrontEndViewModel* VM) { return VM->StatusText.ToString(); };
	auto Key = [](const TCHAR* InKey) { return UPDFrontEndViewModel::Text(InKey).ToString(); };

	// 비밀번호가 틀리면 코어가 정리한 뒤 다시 입력을 받고, 화면은 틀린 사유를 보여 준다.
	auto* VM = NewObject<UPDFrontEndViewModel>();
	FPDSessionOperationResult Failure; Failure.RequestId=FGuid::NewGuid(); Failure.Operation=EPDSessionOperation::Join; Failure.Code=EPDSessionResultCode::PasswordIncorrect;
	VM->TrackedFlowRequestId=Failure.RequestId; VM->TrackedFlowOperation=EPDSessionOperation::Join;
	CallFrontEndHandler(VM, TEXT("HandleFlowState"), FFlowStateParams{EPDGameFlowState::RecoveringJoin});
	TestTrue(TEXT("Cleanup blocks new requests"), VM->bBusy);
	TestEqual(TEXT("Cleanup is announced"), Status(VM), Key(TEXT("Status.JoinRecovering")));
	CallFrontEndHandler(VM, TEXT("HandleFlowState"), FFlowStateParams{EPDGameFlowState::AwaitingPassword});
	CallFrontEndHandler(VM, TEXT("HandlePasswordRequired"), FPendingJoinParams{});
	CallFrontEndHandler(VM, TEXT("HandleFlowFailureDetailed"), FFailureParams{Failure});
	TestFalse(TEXT("Re-entry releases the UI"), VM->bBusy);
	TestTrue(TEXT("Password page opens again"), VM->bAwaitingPassword);
	TestEqual(TEXT("Re-entry shows why it failed"), Status(VM), Key(TEXT("Status.PasswordIncorrect")));
	VM->DeinitializeViewModel();

	// 다시 입력할 수 없는 실패는 정리가 끝난 뒤 실패 사유로 마무리한다.
	VM = NewObject<UPDFrontEndViewModel>();
	Failure.RequestId=FGuid::NewGuid(); Failure.Code=EPDSessionResultCode::SessionFull;
	VM->TrackedFlowRequestId=Failure.RequestId; VM->TrackedFlowOperation=EPDSessionOperation::Join;
	CallFrontEndHandler(VM, TEXT("HandleFlowState"), FFlowStateParams{EPDGameFlowState::RecoveringJoin});
	CallFrontEndHandler(VM, TEXT("HandleFlowState"), FFlowStateParams{EPDGameFlowState::MainMenu});
	TestTrue(TEXT("Waits for the failure reason after cleanup"), VM->bBusy);
	CallFrontEndHandler(VM, TEXT("HandleFlowFailureDetailed"), FFailureParams{Failure});
	TestFalse(TEXT("Failure releases the UI"), VM->bBusy);
	TestFalse(TEXT("No password page for a non-password failure"), VM->bAwaitingPassword);
	TestFalse(TEXT("Successful cleanup is not a cleanup failure"), VM->bJoinCleanupFailed);
	TestEqual(TEXT("Failure reason is shown"), Status(VM), Key(TEXT("Status.SessionFull")));
	VM->DeinitializeViewModel();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndMenuSelectionTest, "PADO.UI.FrontEnd.MenuSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDFrontEndMenuSelectionTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Menu fixture"), World)) return false;
	UPDFrontEndViewModel* VM = NewObject<UPDFrontEndViewModel>();
	FGuid RequestId;
	VM->OnNativeRequest.AddLambda([&RequestId](const FPDFrontEndRequest& Request) { RequestId = Request.RequestId; });
	UPDFrontEndWidget* Screen = CreateWidget<UPDFrontEndWidget>(World);
	Screen->ViewModel = VM;
	// This offscreen world has no Slate input user; actual input routing is covered separately.
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(), TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Screen, false);
	const TSharedRef<SWidget> Slate = Screen->TakeWidget();
	Screen->ShowStartGame();
	FPDFrontEndSlot Slot;
	Slot.bOccupied = true;
	Slot.DisplayName = FText::AsCultureInvariant(TEXT("Fixture"));
	Slot.LastSavedAtUtc = FDateTime(2026, 10, 20, 5, 0, 0);
	VM->CompleteRequest(RequestId, true, FText::GetEmpty(), {Slot}, {});
	const auto Capture = [&](const TCHAR* Name)
	{
		if (!FApp::CanEverRender()) return;
		FWidgetRenderer Renderer(false);
		UTextureRenderTarget2D* Target = Renderer.DrawWidget(Slate, FVector2D(1600, 900));
		if (!Target) return;
		Renderer.DrawWidget(Target, Slate, FVector2D(1600, 900), 0.f);
		FBufferArchive Bytes;
		if (TestTrue(TEXT("Menu renders"), FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes)))
		{
			const FString Folder = FPaths::ProjectSavedDir() / TEXT("Automation/MenuFlow");
			IFileManager::Get().MakeDirectory(*Folder, true);
			TestTrue(TEXT("Menu capture saved"), FFileHelper::SaveArrayToFile(Bytes, *(Folder / Name)));
		}
	};
	Capture(TEXT("Slots.png"));
	Screen->Submit(EPDFrontEndOperation::LoadSlot);
	VM->BackendRequestId = RequestId;
	VM->SelectProfile();
	TestTrue(TEXT("Selection releases the pending slot operation"), !VM->bBusy && VM->bProfileSelected);
	TestTrue(TEXT("Selecting data opens session choices instead of traveling"), Screen->Page == FName(TEXT("Multi")) && World == Screen->GetWorld());
	Capture(TEXT("SessionChoices.png"));
	Screen->NativeOnHandleBackAction();
	TestTrue(TEXT("Back returns to the main page"), Screen->Page == FName(TEXT("Main")));
	VM->HandleProfileSelectionRequired(FPDPendingJoin());
	TestTrue(TEXT("Invitation asks for data from any page"), VM->bAwaitingProfile && Screen->Page == FName(TEXT("Start")));
	VM->CompleteRequest(RequestId, true, FText::GetEmpty(), {Slot}, {});
	VM->CancelPendingJoin();
	TestFalse(TEXT("Cancellation clears the profile selection invitation"), VM->bAwaitingProfile || VM->bPendingJoinReady);
	FPDFrontEndRequest Loading; Loading.Operation = EPDFrontEndOperation::LoadSlot;
	VM->Request(Loading);
	VM->BackendRequestId = RequestId;
	VM->PendingProfileRequestId = 42;
	VM->HandleProfileSelectionRequired(FPDPendingJoin());
	FPDSessionOperationResult Failure; Failure.RequestId=FGuid::NewGuid(); Failure.Operation=EPDSessionOperation::Join; Failure.Code=EPDSessionResultCode::SessionUnavailable;
	VM->HandleFlowFailureDetailed(Failure);
	TestTrue(TEXT("Invitation events do not finish an in-flight profile load"), VM->bBusy && VM->PendingProfileRequestId == 42);
	VM->PendingProfileRequestId = 0;
	VM->SelectProfile();
	Screen->ViewModel = nullptr;
	VM->DeinitializeViewModel();
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndSessionSearchTest, "PADO.UI.FrontEnd.SessionSearch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDFrontEndSessionSearchTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Search fixture"), World)) return false;
	auto* VM = NewObject<UPDFrontEndViewModel>();
	TArray<FPDFrontEndRequest> Requests;
	VM->OnNativeRequest.AddLambda([&Requests](const FPDFrontEndRequest& Request){Requests.Add(Request);});
	auto* Screen = CreateWidget<UPDFrontEndWidget>(World);
	Screen->ViewModel = VM;
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(), TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Screen, false);
	const TSharedRef<SWidget> Slate = Screen->TakeWidget();
	Screen->ShowJoinGame();
	TestEqual(TEXT("Opening the browser queries once"), Requests.Num(), 1);
	TestEqual(TEXT("Loading does not claim the list is empty"), Screen->SessionResults->GetChildrenCount(), 0);
	FPDFrontEndSession First; First.SessionId=TEXT("original-1"); First.DisplayName=FText::FromString(TEXT("PADO 함께")); First.Players=1;
	FPDFrontEndSession Second=First; Second.SessionId=TEXT("original-2"); Second.bRequiresPassword=true; Second.Players=2;
	FPDFrontEndSession Full=First; Full.SessionId=TEXT("original-full"); Full.Players=Full.Capacity;
	FPDFrontEndSession Other=First; Other.SessionId=TEXT("other"); Other.DisplayName=FText::FromString(TEXT("다른 방")); Other.bCanJoin=false;
	VM->CompleteRequest(Requests.Last().RequestId,true,UPDFrontEndViewModel::Text(TEXT("Status.SearchComplete")),{},{First,Second,Full,Other});
	auto* Input = Screen->SessionSearch.Get();
	Input->SetText(FText::FromString(TEXT("  pAdO  ")));
	// Offscreen SetText does not emit the user-edit event until Slate is laid out.
	Input->OnTextChanged.Broadcast(Input->GetText());
	TestTrue(TEXT("Typing keeps the same input widget"), Input==Screen->SessionSearch);
	TestEqual(TEXT("Trimmed case-insensitive search keeps duplicate room titles"), Screen->SessionResults->GetChildrenCount(), 3);
	TestFalse(TEXT("Full rooms remain disabled after filtering"), Screen->SessionResults->GetChildAt(2)->GetIsEnabled());
	Input->OnTextCommitted.Broadcast(Input->GetText(),ETextCommit::OnEnter);
	Screen->FindButton(TEXT("Button_SessionSearch"))->OnClicked().Broadcast();
	TestEqual(TEXT("Typing, Enter and search button never query the backend"), Requests.Num(), 1);
	TestEqual(TEXT("Filtering preserves the cached source list"), VM->Sessions.Num(), 4);
	const auto Rows=VM->GetFilteredSessions(TEXT("함께"));
	TestEqual(TEXT("Korean substring matches"),Rows.Num(),3);
	TestTrue(TEXT("Protected room metadata and original identifier survive"),Rows[1].SessionId==Second.SessionId && Rows[1].bRequiresPassword && Rows[1].Players==2);
	CastChecked<UPDButtonBase>(Screen->SessionResults->GetChildAt(1))->OnClicked().Broadcast();
	TestTrue(TEXT("Filtered duplicate sends its original ID to the existing join request"),Requests.Last().Operation==EPDFrontEndOperation::JoinSession && Requests.Last().Destination==Second.SessionId);
	VM->CompleteRequest(Requests.Last().RequestId,false,UPDFrontEndViewModel::Text(TEXT("Status.SessionExpired")),{},{});
	TestEqual(TEXT("Join failure preserves search text"),Screen->SessionSearch->GetText().ToString(),FString(TEXT("  pAdO  ")));
	VM->bAwaitingPassword=true;
	Screen->HandleStateChanged(nullptr,UPDFrontEndViewModel::FFieldNotificationClassDescriptor::bAwaitingPassword);
	VM->bAwaitingPassword=false;
	Screen->NativeOnHandleBackAction();
	TestEqual(TEXT("Password cancellation preserves the filter"),Screen->SessionResults->GetChildrenCount(),3);
	Screen->FindButton(TEXT("Button_SessionRefresh"))->OnClicked().Broadcast();
	TestTrue(TEXT("Refresh uses the original query operation"),Requests.Last().Operation==EPDFrontEndOperation::QuerySessions);
	Other.DisplayName=FText::FromString(TEXT("새 방"));
	VM->CompleteRequest(Requests.Last().RequestId,true,UPDFrontEndViewModel::Text(TEXT("Status.SearchComplete")),{},{Other});
	TestEqual(TEXT("Refresh retains the search term"),Screen->SessionSearch->GetText().ToString(),FString(TEXT("  pAdO  ")));
	TestTrue(TEXT("No matches displays the authored empty-result text"),Screen->Text_SessionEmpty->IsVisible());
	TestEqual(TEXT("No matches has distinct localized text"),Screen->Text_SessionEmpty->GetText().ToString(),UPDFrontEndViewModel::Text(TEXT("Session.NoMatches")).ToString());
	Screen->SessionSearch->SetText(FText::FromString(TEXT("   ")));
	Screen->SessionSearch->OnTextChanged.Broadcast(Screen->SessionSearch->GetText());
	TestEqual(TEXT("Whitespace shows every latest result"),Screen->SessionResults->GetChildrenCount(),1);
	TestFalse(TEXT("Core unjoinable rooms stay disabled"),Screen->SessionResults->GetChildAt(0)->GetIsEnabled());
	Screen->Query(EPDFrontEndOperation::QuerySessions);
	VM->CompleteRequest(Requests.Last().RequestId,false,UPDFrontEndViewModel::Text(TEXT("Status.SearchFailed")),{},{});
	TestEqual(TEXT("Query failure keeps the previous source snapshot"),VM->Sessions[0].SessionId,Other.SessionId);
	TestEqual(TEXT("Query failure reports the core error"),VM->StatusText.ToString(),UPDFrontEndViewModel::Text(TEXT("Status.SearchFailed")).ToString());
	Screen->Query(EPDFrontEndOperation::QuerySessions);
	VM->CompleteRequest(Requests.Last().RequestId,true,UPDFrontEndViewModel::Text(TEXT("Status.SearchComplete")),{},{});
	TestEqual(TEXT("Empty successful lookup differs from filtered no matches"),Screen->Text_SessionEmpty->GetText().ToString(),UPDFrontEndViewModel::Text(TEXT("Session.Empty")).ToString());
	Screen->ViewModel=nullptr;
	VM->DeinitializeViewModel();
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
#endif
