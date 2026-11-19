#include "UI/Inventory/PDInventoryScreenWidget.h"

#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "Components/Widget.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "UI/Inventory/PDQuantityDialogWidget.h"
#include "UI/Inventory/ViewModel/PDInventoryViewModel.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "UI/PDUISubsystem.h"
#include "UI/Common/PDUIAuthoredLayout.h"

APDServiceNPC* UPDInventoryScreenWidget::FindInventorySaleNPC() const
{
	const auto* Player = GetOwningLocalPlayer();
	const auto* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	const auto* Controller = GetOwningPlayer();
	const auto* Commands = Controller ? Controller->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr;
	if (!UI || !UI->IsInStation() || !Commands || Commands->IsStationServiceLocked()) return nullptr;
	APDServiceNPC* Found = nullptr;
	for (TActorIterator<APDServiceNPC> It(GetWorld()); It; ++It)
	{
		if (!It->ActorHasTag(TEXT("PD.Station.MenuService")) || It->GetDataHandle().RowName != TEXT("NPC_Supplier")) continue;
		const auto* Data = It->GetData();
		if (!Data || !Data->Services.Contains(EPDNPCService::Sell) || !Commands->CanAccessService(**It)) continue;
		if (Found) return nullptr;
		Found = *It;
	}
	return Found;
}

int64 UPDInventoryScreenWidget::GetInventorySaleUnitPrice(const FPDItemInstance& Item) const
{
	if (!Item.ItemId.IsValid() || Item.LoadedAmmo != 0 || !FindInventorySaleNPC() || !GetInventory()
		|| !PDInventoryUI::FindDefinition(this, Item)) return 0;
	const auto* Controller = GetOwningPlayer();
	const auto* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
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
	if (IsRequestPending() || Quantity < 1 || Quantity > Item.Quantity || GetInventorySaleUnitPrice(Item) <= 0) return;
	auto* NPC = FindInventorySaleNPC();
	auto* Commands = GetOwningPlayer()->FindComponentByClass<UPDInventoryCommandComponent>();
	if (!NPC || !Commands) return;
	InventorySalePreviousNPC = Cast<APDServiceNPC>(Commands->GetOpenedService());
	InventorySaleItem = Item; InventorySaleSlot = SlotIndex; InventorySaleQuantity = Quantity; bInventorySaleStash = bStash;
	InventorySaleNPC = NPC; bInventorySalePending = true; bInventorySaleSubmitted = false; InventorySaleElapsed = 0.f;
	CapturePopupFocus();
	ViewModel->ShowServiceStatus(NSLOCTEXT("PADO.Inventory", "SalePending", "판매 처리 중…"), false);
	Commands->RequestOpenStationService(NPC->GetDataHandle().RowName);
}

bool UPDInventoryScreenWidget::OwnsInventorySaleSession(const APDServiceNPC* NPC) const
{
	// A temporary sale must not retarget the merchant screen underneath the inventory.
	return bInventorySalePending;
}

void UPDInventoryScreenWidget::AdvanceInventorySale(const float DeltaSeconds)
{
	if (!bInventorySalePending) return;
	InventorySaleElapsed += DeltaSeconds;
	auto* NPC = InventorySaleNPC.Get();
	auto* Controller = GetOwningPlayer();
	auto* Commands = Controller ? Controller->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr;
	if (!NPC || !Commands || Commands->IsStationServiceLocked())
	{
		EndInventorySale(NSLOCTEXT("PADO.Inventory", "SaleUnavailable", "지금은 판매할 수 없습니다."), true); return;
	}
	if (!bInventorySaleSubmitted)
	{
		if (Commands->GetOpenedService() != NPC)
		{
			if (InventorySaleElapsed >= 10.f) EndInventorySale(NSLOCTEXT("PADO.Inventory", "SaleConnectFailed", "상인 연결을 확인한 뒤 다시 시도하세요."), true);
			return;
		}
		InventorySaleModel = NewObject<UPDTradeViewModel>(this);
		InventorySaleBinding = NewObject<UPDServiceTradeBinding>(this);
		const FName StackId = PDInventoryViewData::MakeStackId(InventorySaleItem, InventorySaleSlot, bInventorySaleStash);
		if (!InventorySaleBinding->Initialize(NPC, Controller, InventorySaleModel))
		{
			EndInventorySale(NSLOCTEXT("PADO.Inventory", "SaleConnectFailed", "상인 연결을 확인한 뒤 다시 시도하세요."), true); return;
		}
		InventorySaleModel->SetMode(EPDTradeMode::Sell);
		if (!InventorySaleModel->AddSellItem(StackId, InventorySaleQuantity) || !InventorySaleModel->CanConfirm())
		{
			EndInventorySale(NSLOCTEXT("PADO.Inventory", "SaleItemChanged", "아이템 상태가 바뀌었습니다. 다시 선택하세요."), true); return;
		}
		bInventorySaleSubmitted = true;
		InventorySaleModel->ConfirmTrade();
	}
	if (bInventorySaleSubmitted && InventorySaleModel && !InventorySaleModel->bBusy)
	{
		if (InventorySaleBinding && InventorySaleBinding->WasLastRequestSuccessful()) PDUIAuthored::PlayMotion(*this, TEXT("SaleConfirmed"));
		EndInventorySale(InventorySaleModel->StatusText, true);
	}
}

void UPDInventoryScreenWidget::EndInventorySale(const FText& Message, const bool bRestoreStash)
{
	if (!bInventorySalePending) return;
	const FText ResultMessage = Message;
	const auto* NPC = InventorySaleNPC.Get();
	// Keep ownership until closing the endpoint; its synchronous notification must not open a vendor screen.
	if (InventorySaleBinding) InventorySaleBinding->Shutdown();
	InventorySaleBinding = nullptr; InventorySaleModel = nullptr;
	if (auto* Controller = GetOwningPlayer())
		if (auto* Commands = Controller->FindComponentByClass<UPDInventoryCommandComponent>())
		{
			auto* Previous = InventorySalePreviousNPC.Get();
			if (Previous && Previous->ActorHasTag(TEXT("PD.Station.MenuService")) && Commands->CanAccessService(*Previous))
			{
				if (Commands->GetOpenedService() != Previous) Commands->RequestOpenStationService(Previous->GetDataHandle().RowName);
			}
			else if (NPC && Commands->GetOpenedService() == NPC) Commands->CloseService(NPC);
		}
	bInventorySalePending = false; bInventorySaleSubmitted = false; InventorySaleNPC.Reset();
	InventorySalePreviousNPC.Reset();
	if (auto* Controller = GetOwningPlayer(); Controller && Controller->HasAuthority())
		if (auto* Player = GetOwningLocalPlayer()) Player->GetSubsystem<UPDUISubsystem>()->RefreshServiceScreen();
	RestorePopupFocus();
	if (HasCurrentView())
	{
		ViewModel->ShowServiceStatus(ResultMessage, bRestoreStash && IsActivated());
		// The stash may already be open, so ending the sale might not fire another container change.
		if (IsActivated()) RefreshExternal();
	}
}
