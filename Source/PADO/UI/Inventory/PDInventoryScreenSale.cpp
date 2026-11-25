#include "UI/Inventory/PDInventoryScreenWidget.h"

#include "Engine/LocalPlayer.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDQuantityDialogWidget.h"
#include "UI/Inventory/ViewModel/PDInventoryViewModel.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/PDUISettings.h"
#include "UI/PDUISubsystem.h"
#include "UI/Common/PDUIAudio.h"
#include "UI/Common/PDUIAuthoredLayout.h"

int64 UPDInventoryScreenWidget::GetInventorySaleUnitPrice(const FPDItemInstance& Item) const
{
	if (!Item.ItemId.IsValid() || Item.LoadedAmmo != 0 || !GetInventory() || !PDInventoryUI::FindDefinition(this, Item)) return 0;
	const auto* Controller = GetOwningPlayer();
	const auto* Commands = Controller ? Controller->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr;
	const auto* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
	if (!Commands || Commands->IsStationServiceLocked() || !Service || !Service->FindInventorySaleVendor()) return 0;
	const auto* Table = Service ? Service->GetServiceItems() : nullptr;
	if (!Table) return 0;
	for (const auto& Name : Table->GetRowNames())
		if (const auto* Row = Table->FindRow<FPDServiceItemData>(Name, TEXT("Inventory sale"), false); Row && Row->ItemId == Item.ItemId)
			return FMath::Max(Row->SellPrice, 0);
	return 0;
}

void UPDInventoryScreenWidget::RequestInventorySale(const FPDItemInstance& Item, const int32 SlotIndex, const bool bStash)
{
	if (!IsActivated() || IsRequestPending() || GetInventorySaleUnitPrice(Item) <= 0) return;
	CloseQuantityDialog(); HideItemMenu(); HideTooltip();
	const auto* Player = GetOwningLocalPlayer();
	auto* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (auto* Requests = Player ? Player->GetSubsystem<UPDServiceRequestSubsystem>() : nullptr)
	{
		if (HandlePreviousInventorySale(*Requests)) return;
	}
	const auto Class = GetDefault<UPDInventoryUISettings>()->QuantityDialogClass.LoadSynchronous();
	CapturePopupFocus();
	auto* Dialog = UI && Class ? Cast<UPDQuantityDialogWidget>(UI->PushWidgetToLayer(EPDUILayer::Modal, Class)) : nullptr;
	if (!Dialog) { RestorePopupFocus(); return; }
	const TWeakObjectPtr<UPDInventoryScreenWidget> WeakScreen(this);
	Dialog->Setup(NSLOCTEXT("PADO.Inventory", "SaleTitle", "아이템 판매"), PDInventoryUI::GetDisplayName(PDInventoryUI::FindDefinition(this, Item), Item),
		1, Item.Quantity, Item.Quantity, [WeakScreen, Item, SlotIndex, bStash](const int32 Quantity)
		{
			if (auto* Screen = WeakScreen.Get(); Screen && Screen->IsActivated())
			{
				Screen->CloseQuantityDialog();
				Screen->BeginInventorySale(Item, SlotIndex, bStash, Quantity);
			}
		}, [WeakScreen] { if (auto* Screen = WeakScreen.Get()) Screen->CloseQuantityDialog(); });
	Dialog->SetSaleUnitPrice(GetInventorySaleUnitPrice(Item));
	QuantityDialog = Dialog;
}

void UPDInventoryScreenWidget::BeginInventorySale(const FPDItemInstance& Item, const int32 SlotIndex, const bool bStash, const int32 Quantity)
{
	if (IsRequestPending() || !HasCurrentView() || SlotIndex == INDEX_NONE || (bStash && !IsStashOpen())
		|| Quantity < 1 || Quantity > Item.Quantity || GetInventorySaleUnitPrice(Item) <= 0) return;
	const auto* Player = GetOwningLocalPlayer();
	auto* Requests = Player ? Player->GetSubsystem<UPDServiceRequestSubsystem>() : nullptr;
	const auto* Controller = GetOwningPlayer();
	const auto* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
	const auto* NPC = Service ? Service->FindInventorySaleVendor() : nullptr;
	if (!Requests || !NPC) return;
	if (HandlePreviousInventorySale(*Requests)) return;

	FPDServiceRequest Request;
	Request.bInventorySale = true;
	Request.Service = EPDServiceType::Sell;
	Request.NpcId = NPC->GetDataHandle().RowName;
	Request.TargetId = Item.ItemId;
	Request.Quantity = Quantity;
	Request.ViewRevision = Service->GetRuntimeState().Revision;
	FPDServiceSlot& SourceSlot = Request.SourceSlots.AddDefaulted_GetRef();
	SourceSlot.bStash = bStash;
	SourceSlot.SlotIndex = SlotIndex;
	SourceSlot.Quantity = Quantity;
	SourceSlot.InstanceId = Item.InstanceId;
	SubmitInventorySale(*Requests, Request);
}

bool UPDInventoryScreenWidget::HandlePreviousInventorySale(UPDServiceRequestSubsystem& Requests)
{
	const auto* Retry = Requests.GetRetryRequest();
	if (!Retry) return false;
	if (Retry->bInventorySale) ConfirmInventorySaleRetry(Requests, Retry->RequestId);
	else ViewModel->ShowServiceStatus(NSLOCTEXT("PADO.Inventory", "ResolveVendorSale", "상인 화면에서 이전 거래 결과를 먼저 확인하세요."));
	return true;
}

void UPDInventoryScreenWidget::ConfirmInventorySaleRetry(UPDServiceRequestSubsystem& Requests, const int64 RequestId)
{
	const auto* Player = GetOwningLocalPlayer();
	auto* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (!UI) return;
	FPDConfirmDialogArgs Args;
	Args.Title = NSLOCTEXT("PADO.Inventory", "SaleRetryTitle", "이전 판매 결과 확인");
	Args.Body = NSLOCTEXT("PADO.Inventory", "SaleRetryBody", "이전 판매 요청의 결과를 받지 못했습니다. 같은 요청을 다시 보내 결과를 확인할까요?");
	Args.ConfirmText = NSLOCTEXT("PADO.Inventory", "SaleRetryConfirm", "다시 확인");
	Args.CancelText = NSLOCTEXT("PADO.Inventory", "SaleRetryCancel", "취소");
	Args.OnClosed = [WeakScreen = TWeakObjectPtr<UPDInventoryScreenWidget>(this),
		WeakRequests = TWeakObjectPtr<UPDServiceRequestSubsystem>(&Requests), RequestId, Session = ViewSession](EPDConfirmDialogResult Result)
	{
		auto* Screen = WeakScreen.Get();
		auto* Subsystem = WeakRequests.Get();
		const auto* Retry = Subsystem ? Subsystem->GetRetryRequest() : nullptr;
		if (Result == EPDConfirmDialogResult::Confirmed && Screen && Screen->IsActivated()
			&& Screen->ViewSession == Session && Screen->HasCurrentView()
			&& !Screen->IsRequestPending() && Retry && Retry->RequestId == RequestId)
		{
			const FPDServiceRequest Request = *Retry;
			Screen->SubmitInventorySale(*Subsystem, Request);
		}
	};
	UI->ShowConfirmDialog(MoveTemp(Args));
}

void UPDInventoryScreenWidget::SubmitInventorySale(UPDServiceRequestSubsystem& Requests, const FPDServiceRequest& Request)
{
	bInventorySalePending = true;
	InventorySaleRequests = &Requests;
	Requests.OnServiceRequestComplete.AddUniqueDynamic(this, &ThisClass::HandleInventorySaleResult);
	CapturePopupFocus();
	ViewModel->ShowServiceStatus(NSLOCTEXT("PADO.Inventory", "SalePending", "판매 처리 중…"));
	const FPDServiceResult Receipt = Request.RequestId == 0 ? Requests.RequestService(Request) : Requests.RetryLastRequest();
	if (!bInventorySalePending) return;
	InventorySaleRequestId = Receipt.RequestId;
	if (Receipt.Code != EPDServiceResultCode::Pending)
	{
		InventorySaleResult = Receipt;
		AdvanceInventorySale();
	}
}

void UPDInventoryScreenWidget::HandleInventorySaleResult(const FPDServiceResult& Result)
{
	if (!bInventorySalePending || InventorySaleRequestId == 0 || Result.RequestId != InventorySaleRequestId) return;
	InventorySaleResult = Result;
	AdvanceInventorySale();
}

void UPDInventoryScreenWidget::AdvanceInventorySale()
{
	if (!InventorySaleResult.IsSet()) return;
	const auto& Result = InventorySaleResult.GetValue();
	if (Result.IsSuccess())
	{
		const auto* Inventory = GetInventory();
		const auto* Controller = GetOwningPlayer();
		const auto* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
		if (!Inventory || !Service || Inventory->GetRevision() < Result.InventoryRevision
			|| Service->GetRuntimeState().Revision < Result.NewRevision) return;
		PDUIAuthored::PlayMotion(*this, TEXT("SaleConfirmed"));
	}
	PDUIAudio::Play(this, Result.IsSuccess() ? EPDUIFeedbackSound::ActionSuccess : EPDUIFeedbackSound::ActionFailure);
	const bool bTimedOut = Result.Code == EPDServiceResultCode::TimedOut;
	const int64 RequestId = Result.RequestId;
	const auto Requests = InventorySaleRequests;
	EndInventorySale(bTimedOut
		? NSLOCTEXT("PADO.Inventory", "SaleRetryHint", "판매 결과를 확인하지 못했습니다. 판매 메뉴를 다시 열어 이전 결과를 확인하세요.")
		: UPDServiceViewModel::DescribeResult(Result, this));
	if (bTimedOut && IsActivated())
		if (auto* Subsystem = Requests.Get()) ConfirmInventorySaleRetry(*Subsystem, RequestId);
}

void UPDInventoryScreenWidget::EndInventorySale(const FText& Message)
{
	if (!bInventorySalePending) return;
	if (auto* Requests = InventorySaleRequests.Get())
		Requests->OnServiceRequestComplete.RemoveDynamic(this, &ThisClass::HandleInventorySaleResult);
	InventorySaleRequests.Reset();
	InventorySaleRequestId = 0;
	InventorySaleResult.Reset();
	bInventorySalePending = false;
	RestorePopupFocus();
	if (HasCurrentView())
	{
		ViewModel->ShowServiceStatus(Message);
		if (IsActivated()) RefreshExternal();
	}
}
