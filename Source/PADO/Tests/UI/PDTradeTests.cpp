#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "HAL/PlatformTime.h"

namespace
{
	FPDTradeSnapshot MakeTradeSnapshot()
	{
		FPDTradeSnapshot State;
		State.ShopId = TEXT("TestShop");
		State.Revision = 1;
		State.Credits = 500;
		FPDTradeItem Offer;
		Offer.EntryId = TEXT("OfferBandage");
		Offer.ItemId = TEXT("Bandage");
		Offer.UnitPrice = 120;
		Offer.AvailableQuantity = 10;
		State.Offers.Add(Offer);
		for (int32 Index = 0; Index <= UPDTradeViewModel::SellSlotCount; ++Index)
		{
			FPDTradeItem Stack;
			Stack.EntryId = FName(*FString::Printf(TEXT("Stack%d"), Index));
			Stack.ItemId = TEXT("Material");
			Stack.UnitPrice = 30;
			Stack.AvailableQuantity = 4;
			State.SellableStacks.Add(Stack);
		}
		return State;
	}

	struct FTradeTimeoutContext
	{
		UPDTradeViewModel* VM = nullptr;
		FAutomationTestBase* Test = nullptr;
		FGuid RequestId;
		double StartedAt = 0;
	};
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FWaitForPDTradeTimeout, TSharedPtr<FTradeTimeoutContext>, Context);
bool FWaitForPDTradeTimeout::Update()
{
	if (Context->VM->bBusy && FPlatformTime::Seconds() - Context->StartedAt < 25.0) return false;
	Context->Test->TestFalse(TEXT("Timeout releases busy UI"), Context->VM->bBusy);
	Context->Test->TestTrue(TEXT("Uncertain outcome requires authoritative refresh"), Context->VM->bNeedsRefresh);
	Context->Test->TestFalse(TEXT("Late response ignored"), Context->VM->CompleteRequest(Context->RequestId, true, FText::GetEmpty(), MakeTradeSnapshot()));
	Context->Test->TestFalse(TEXT("Timeout cannot cause a blind retry"), Context->VM->ConfirmTrade());
	Context->Test->TestEqual(TEXT("Timeout leaves credits untouched"), Context->VM->Snapshot.Credits, int64(500));
	Context->VM->DeinitializeViewModel();
	Context->VM->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradeTimeoutTest, "PADO.UI.Trade.Timeout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradeTimeoutTest::RunTest(const FString&)
{
	auto Context = MakeShared<FTradeTimeoutContext>();
	Context->Test = this;
	Context->VM = NewObject<UPDTradeViewModel>();
	Context->VM->AddToRoot();
	Context->VM->SetSnapshot(MakeTradeSnapshot());
	Context->VM->OnNativeRequest.AddLambda([Context](const FPDTradeRequest& Request) { Context->RequestId = Request.RequestId; });
	Context->StartedAt = FPlatformTime::Seconds();
	TestTrue(TEXT("Pending trade dispatched"), Context->VM->ConfirmTrade());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForPDTradeTimeout(Context));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradePurchaseTest, "PADO.UI.Trade.PurchaseBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradePurchaseTest::RunTest(const FString&)
{
	auto* VM = NewObject<UPDTradeViewModel>();
	TestFalse(TEXT("No snapshot cannot confirm"), VM->CanConfirm());
	TestTrue(TEXT("Authoritative snapshot accepted"), VM->SetSnapshot(MakeTradeSnapshot()));
	TestEqual(TEXT("Credits bound purchase quantity below stock"), VM->GetMaxBuyQuantity(), 4);
	TestFalse(TEXT("Cannot exceed available credits"), VM->SetBuyQuantity(5));
	TestFalse(TEXT("Zero quantity rejected"), VM->SetBuyQuantity(0));
	TestTrue(TEXT("Affordable quantity selected"), VM->SetBuyQuantity(4));
	int64 Total;
	TestTrue(TEXT("Price computed"), VM->GetTotalPrice(Total));
	TestEqual(TEXT("Four bandages total"), Total, int64(480));
	TestFalse(TEXT("Missing backend cannot fabricate purchase"), VM->ConfirmTrade());
	TestEqual(TEXT("Credits untouched by missing backend"), VM->Snapshot.Credits, int64(500));
	VM->OnNativeRequest.AddLambda([](const FPDTradeRequest&) {});
	TestTrue(TEXT("Connected valid draft can confirm"), VM->CanConfirm());
	auto State = MakeTradeSnapshot();
	State.Revision = 2;
	State.Offers[0].AvailableQuantity = 0;
	TestTrue(TEXT("Out-of-stock snapshot accepted"), VM->SetSnapshot(State));
	TestFalse(TEXT("Out-of-stock purchase blocked"), VM->CanConfirm());
	State.Revision = 3;
	State.Offers[0].AvailableQuantity = 5;
	State.Offers[0].UnitPrice = 0;
	VM->SetSnapshot(State);
	TestEqual(TEXT("Free offer bounded by stock"), VM->GetMaxBuyQuantity(), 5);
	VM->DeinitializeViewModel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradeSaleTest, "PADO.UI.Trade.SaleStackOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradeSaleTest::RunTest(const FString&)
{
	auto* VM = NewObject<UPDTradeViewModel>();
	VM->SetSnapshot(MakeTradeSnapshot());
	VM->SetMode(EPDTradeMode::Sell);
	TestFalse(TEXT("Item type cannot be used as owned stack ID"), VM->AddSellItem(TEXT("Material")));
	TestTrue(TEXT("Register owned stack"), VM->AddSellItem(TEXT("Stack0"), 2));
	TestTrue(TEXT("Same stack merges within owned quantity"), VM->AddSellItem(TEXT("Stack0"), 2));
	TestEqual(TEXT("Stack merged into one slot"), VM->SellLines.Num(), 1);
	TestFalse(TEXT("Cannot register more than owned stack"), VM->AddSellItem(TEXT("Stack0")));
	TestTrue(TEXT("Distinct stack of same item uses distinct slot"), VM->AddSellItem(TEXT("Stack1")));
	constexpr int32 Slots = UPDTradeViewModel::SellSlotCount;
	for (int32 Index = 2; Index < Slots; ++Index) VM->AddSellItem(FName(*FString::Printf(TEXT("Stack%d"), Index)));
	TestEqual(TEXT("Every sale slot filled"), VM->SellLines.Num(), Slots);
	const FName Extra(*FString::Printf(TEXT("Stack%d"), Slots));
	TestFalse(TEXT("One more distinct stack rejected"), VM->AddSellItem(Extra));
	int64 Total;
	TestTrue(TEXT("Sale total valid"), VM->GetTotalPrice(Total));
	TestEqual(TEXT("All stack quantities included"), Total, int64(4 * 30 + (Slots - 1) * 30));
	TestTrue(TEXT("Quantity can be reduced"), VM->SetSellQuantity(TEXT("Stack0"), 1));
	TestTrue(TEXT("Slot can be removed"), VM->RemoveSellItem(TEXT("Stack1")));
	TestTrue(TEXT("Freed slot accepts another owned stack"), VM->AddSellItem(Extra));
	VM->ResetDraft();
	TestTrue(TEXT("Reset clears draft only"), VM->SellLines.IsEmpty());
	TestEqual(TEXT("Reset does not consume inventory"), VM->Snapshot.SellableStacks[0].AvailableQuantity, 4);
	VM->DeinitializeViewModel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradeRequestTest, "PADO.UI.Trade.RequestLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradeRequestTest::RunTest(const FString&)
{
	auto* VM = NewObject<UPDTradeViewModel>();
	VM->SetSnapshot(MakeTradeSnapshot());
	FPDTradeRequest Sent;
	int32 Sends = 0;
	VM->OnNativeRequest.AddLambda([&](const FPDTradeRequest& Request) { Sent = Request; ++Sends; });
	TestTrue(TEXT("Request dispatched"), VM->ConfirmTrade());
	TestEqual(TEXT("One request"), Sends, 1);
	TestEqual(TEXT("Request carries snapshot revision"), Sent.SnapshotRevision, int64(1));
	TestEqual(TEXT("Intent identifies offered entry"), Sent.Lines[0].EntryId, FName(TEXT("OfferBandage")));
	TestFalse(TEXT("Duplicate request blocked"), VM->ConfirmTrade());
	TestFalse(TEXT("Busy draft cannot change mode"), VM->SetMode(EPDTradeMode::Sell));
	TestFalse(TEXT("Busy shop cannot change"), VM->SetSnapshot(MakeTradeSnapshot()));
	TestFalse(TEXT("Stale response ignored"), VM->CompleteRequest(FGuid::NewGuid(), true, FText::GetEmpty(), MakeTradeSnapshot()));
	TestTrue(TEXT("Still busy after stale response"), VM->bBusy);
	TestTrue(TEXT("Failure releases UI"), VM->CompleteRequest(Sent.RequestId, false, FText::GetEmpty(), FPDTradeSnapshot()));
	TestEqual(TEXT("Failure preserves credits"), VM->Snapshot.Credits, int64(500));
	TestEqual(TEXT("Failure preserves stock"), VM->Snapshot.Offers[0].AvailableQuantity, 10);
	TestTrue(TEXT("Retry dispatched"), VM->ConfirmTrade());
	auto Updated = MakeTradeSnapshot();
	Updated.Revision = 2;
	Updated.Credits = 380;
	Updated.Offers[0].AvailableQuantity = 9;
	TestTrue(TEXT("Fresh authoritative success accepted"), VM->CompleteRequest(Sent.RequestId, true, FText::GetEmpty(), Updated));
	TestEqual(TEXT("Credits come from response"), VM->Snapshot.Credits, int64(380));
	TestFalse(TEXT("Completed response cannot be replayed"), VM->CompleteRequest(Sent.RequestId, true, FText::GetEmpty(), Updated));
	VM->ConfirmTrade();
	VM->HandlePlayerControllerChanged(nullptr);
	TestFalse(TEXT("Controller change invalidates the former NPC snapshot"), VM->bSnapshotKnown);
	TestFalse(TEXT("Controller change releases the old UI wait"), VM->bBusy);
	TestFalse(TEXT("Old-world completion cannot update a new context"), VM->CompleteRequest(Sent.RequestId, true, FText::GetEmpty(), Updated));
	VM->DeinitializeViewModel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradeSnapshotTest, "PADO.UI.Trade.SnapshotValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradeSnapshotTest::RunTest(const FString&)
{
	auto* VM = NewObject<UPDTradeViewModel>();
	VM->SetSnapshot(MakeTradeSnapshot());
	VM->SetBuyQuantity(4);
	VM->AddSellItem(TEXT("Stack0"), 4);
	auto State = MakeTradeSnapshot();
	State.Revision = 2;
	State.Credits = 120;
	State.SellableStacks[0].AvailableQuantity = 1;
	VM->SetSnapshot(State);
	TestEqual(TEXT("Draft purchase reconciled to new credits"), VM->BuyQuantity, 1);
	TestEqual(TEXT("Draft sale reconciled to owned quantity"), VM->SellLines[0].Quantity, 1);
	TestFalse(TEXT("Older revision cannot replace current state"), VM->SetSnapshot(MakeTradeSnapshot()));
	const FPDTradeItem DuplicateOffer = State.Offers[0];
	State.Offers.Add(DuplicateOffer);
	TestFalse(TEXT("Duplicate offer IDs rejected"), VM->SetSnapshot(State));
	TestEqual(TEXT("Invalid snapshot preserves existing catalog"), VM->Snapshot.Offers.Num(), 1);
	FGuid Id;
	VM->OnNativeRequest.AddLambda([&](const FPDTradeRequest& Request) { Id = Request.RequestId; });
	VM->ConfirmTrade();
	TestFalse(TEXT("Success without a newer revision is rejected"), VM->CompleteRequest(Id, true, FText::GetEmpty(), VM->Snapshot));
	TestTrue(TEXT("Malformed completion requires authoritative refresh"), VM->bNeedsRefresh);
	TestFalse(TEXT("Unknown outcome cannot be retried blindly"), VM->ConfirmTrade());
	State = MakeTradeSnapshot();
	State.Revision = 3;
	VM->SetSnapshot(State);
	TestFalse(TEXT("Fresh external state clears refresh gate"), VM->bNeedsRefresh);
	State.ShopId = TEXT("DifferentShop");
	VM->SetSnapshot(State);
	TestTrue(TEXT("Shop switch clears sale draft"), VM->SellLines.IsEmpty());
	VM->DeinitializeViewModel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDTradeOverflowTest, "PADO.UI.Trade.OverflowAndInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDTradeOverflowTest::RunTest(const FString&)
{
	auto* VM = NewObject<UPDTradeViewModel>();
	auto State = MakeTradeSnapshot();
	for (auto& Stack : State.SellableStacks)
	{
		Stack.UnitPrice = MAX_int32;
		Stack.AvailableQuantity = MAX_int32;
	}
	VM->SetSnapshot(State);
	VM->SetMode(EPDTradeMode::Sell);
	for (int32 Index = 0; Index < 3; ++Index) VM->AddSellItem(State.SellableStacks[Index].EntryId, MAX_int32);
	int64 Total;
	TestFalse(TEXT("Overflowing sale total rejected"), VM->GetTotalPrice(Total));
	VM->OnNativeRequest.AddLambda([](const FPDTradeRequest&) {});
	TestFalse(TEXT("Overflow cannot be submitted"), VM->CanConfirm());
	const auto* Screen = GetDefault<UPDNPCTradeWidget>();
	TestTrue(TEXT("NPC screen blocks game input"), Screen->GetDesiredInputConfig()->GetInputMode() == ECommonInputMode::Menu);
	VM->DeinitializeViewModel();
	return true;
}
#endif
