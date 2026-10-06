#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"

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
