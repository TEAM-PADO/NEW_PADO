#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"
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
	TestFalse(TEXT("Unavailable save API does not fabricate known slots"), Context->ViewModel->bSlotsKnown);
	TestFalse(TEXT("Unavailable save API does not leave the UI busy"), Context->ViewModel->bBusy);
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
#endif
