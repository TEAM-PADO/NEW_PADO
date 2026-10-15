#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"

namespace
{
	struct FSessionBridgeTestContext
	{
		UGameInstance* Instance = nullptr;
		UPDFrontEndViewModel* ViewModel = nullptr;
		FAutomationTestBase* Test = nullptr;
		double StartedAt = 0;
		void Cleanup()
		{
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

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FWaitForPDSessionSearch, TSharedPtr<FSessionBridgeTestContext>, Context);
bool FWaitForPDSessionSearch::Update()
{
	if (Context->ViewModel->bBusy && FPlatformTime::Seconds() - Context->StartedAt < 12.0) return false;
	Context->Test->TestFalse(TEXT("Actual session search completion releases the UI"), Context->ViewModel->bBusy);
	const FString Status = Context->ViewModel->StatusText.ToString();
	Context->Test->TestTrue(TEXT("Search completion or failure uses localized text"),
		Status == UPDFrontEndViewModel::Text(TEXT("Status.SearchComplete")).ToString() ||
		Status == UPDFrontEndViewModel::Text(TEXT("Status.SearchFailed")).ToString());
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
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Context->Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Context->Instance->GetWorldContext(), Context->Instance, false);
	FString Error;
	ULocalPlayer* Player = Context->Instance->CreateLocalPlayer(0, Error, false);
	Context->ViewModel = NewObject<UPDFrontEndViewModel>();
	Context->ViewModel->AddToRoot();
	Context->ViewModel->InitializeViewModel(Player);
	TestTrue(TEXT("Session creation is available without save slots"), Context->ViewModel->bCanCreateSession);
	TestTrue(TEXT("Password access is wired to the real game flow"), Context->ViewModel->bSupportsFriendsPassword);
	FPDFrontEndRequest Request;
	Request.Operation = EPDFrontEndOperation::QuerySlots;
	Context->ViewModel->Request(Request);
	// 저장 기능의 파일 존재 확인으로 세 슬롯을 모두 알려 준다. 실제 저장 파일 유무는 개발 PC마다 다르다.
	TestTrue(TEXT("Profile API reports slot occupancy"), Context->ViewModel->bSlotsKnown);
	TestEqual(TEXT("Every planned slot is listed"), Context->ViewModel->Slots.Num(), UPDFrontEndViewModel::MaxSlots);
	TestFalse(TEXT("Slot query does not leave the UI busy"), Context->ViewModel->bBusy);
	Request.Operation = EPDFrontEndOperation::DeleteSlot;
	Request.SlotIndex = 0;
	Context->ViewModel->Request(Request);
	TestEqual(TEXT("Delete stays unavailable until the core provides it"), Context->ViewModel->StatusText.ToString(),
		UPDFrontEndViewModel::Text(TEXT("Slots.DeletePending")).ToString());
	Request.Operation = EPDFrontEndOperation::StartGame;
	Context->ViewModel->Request(Request);
	TestEqual(TEXT("Missing room name is reported without starting travel"), Context->ViewModel->StatusText.ToString(),
		UPDFrontEndViewModel::Text(TEXT("Status.InputRequired")).ToString());
	Request.Operation = EPDFrontEndOperation::QuerySessions;
	Context->StartedAt = FPlatformTime::Seconds();
	TestTrue(TEXT("UI dispatches to the actual session search API"), Context->ViewModel->Request(Request));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForPDSessionSearch(Context));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndSessionErrorTest, "PADO.UI.FrontEnd.SessionErrors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDFrontEndSessionErrorTest::RunTest(const FString&)
{
	TestEqual(TEXT("Server password rejection is translated"), UPDFrontEndViewModel::SessionErrorText(TEXT("The room password is incorrect.")).ToString(),
		UPDFrontEndViewModel::Text(TEXT("Status.PasswordIncorrect")).ToString());
	TestEqual(TEXT("Server admission closure is translated"), UPDFrontEndViewModel::SessionErrorText(TEXT("The station is no longer accepting new players.")).ToString(),
		UPDFrontEndViewModel::Text(TEXT("Status.JoinClosed")).ToString());
	TestEqual(TEXT("Unknown errors do not expose raw connection URLs or passwords"), UPDFrontEndViewModel::SessionErrorText(TEXT("steam.example?PDPassword=secret")).ToString(),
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

	// 슬롯 ID는 저장 기능의 형식(영문·숫자)을 지키고 번호마다 다르다.
	FString First, Second;
	TestTrue(TEXT("Slot id accepted by the profile API"), UPDProfileSubsystem::MakeSlotName(UPDFrontEndViewModel::ResolveOwnerId(nullptr), UPDFrontEndViewModel::SlotIdOf(0), First));
	UPDProfileSubsystem::MakeSlotName(UPDFrontEndViewModel::ResolveOwnerId(nullptr), UPDFrontEndViewModel::SlotIdOf(1), Second);
	TestNotEqual(TEXT("Slots map to different files"), First, Second);
	TestFalse(TEXT("Offline owner id is never empty"), UPDFrontEndViewModel::ResolveOwnerId(nullptr).IsEmpty());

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
	struct FErrorParams { FString Error; };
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
	CallFrontEndHandler(VM, TEXT("HandleFlowState"), FFlowStateParams{EPDGameFlowState::RecoveringJoin});
	TestTrue(TEXT("Cleanup blocks new requests"), VM->bBusy);
	TestEqual(TEXT("Cleanup is announced"), Status(VM), Key(TEXT("Status.JoinRecovering")));
	CallFrontEndHandler(VM, TEXT("HandleFlowState"), FFlowStateParams{EPDGameFlowState::AwaitingPassword});
	CallFrontEndHandler(VM, TEXT("HandlePasswordRequired"), FPendingJoinParams{});
	CallFrontEndHandler(VM, TEXT("HandlePasswordRejected"), FErrorParams{TEXT("The room password is incorrect.")});
	TestFalse(TEXT("Re-entry releases the UI"), VM->bBusy);
	TestTrue(TEXT("Password page opens again"), VM->bAwaitingPassword);
	TestEqual(TEXT("Re-entry shows why it failed"), Status(VM), Key(TEXT("Status.PasswordIncorrect")));
	VM->DeinitializeViewModel();

	// 다시 입력할 수 없는 실패는 정리가 끝난 뒤 실패 사유로 마무리한다.
	VM = NewObject<UPDFrontEndViewModel>();
	CallFrontEndHandler(VM, TEXT("HandleFlowState"), FFlowStateParams{EPDGameFlowState::RecoveringJoin});
	CallFrontEndHandler(VM, TEXT("HandleFlowState"), FFlowStateParams{EPDGameFlowState::PersonalBase});
	TestTrue(TEXT("Waits for the failure reason after cleanup"), VM->bBusy);
	CallFrontEndHandler(VM, TEXT("HandleFlowFailed"), FErrorParams{TEXT("The session is full.")});
	TestFalse(TEXT("Failure releases the UI"), VM->bBusy);
	TestFalse(TEXT("No password page for a non-password failure"), VM->bAwaitingPassword);
	TestFalse(TEXT("Successful cleanup is not a cleanup failure"), VM->bJoinCleanupFailed);
	TestEqual(TEXT("Failure reason is shown"), Status(VM), Key(TEXT("Status.SessionFull")));
	VM->DeinitializeViewModel();
	return true;
}
#endif
