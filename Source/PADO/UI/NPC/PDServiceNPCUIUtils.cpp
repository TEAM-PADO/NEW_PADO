// Copyright PADO. All Rights Reserved.

#include "UI/NPC/PDServiceNPCUIUtils.h"

#include "Engine/Texture2D.h"
#include "NPC/PDServiceNPC.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Quest/PDQuestDefinition.h"
#include "UI/NPC/Quest/PDQuestSnapshot.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDTradeInventoryPanel.h"

namespace PDServiceNPCUI
{
	TArray<EPDServiceTab> GetTabs(const EPDServiceNPCRole Role)
	{
		switch (Role)
		{
		case EPDServiceNPCRole::Blacksmith:
			return {EPDServiceTab::Trade, EPDServiceTab::Craft, EPDServiceTab::Quest};
		case EPDServiceNPCRole::CoreSpecialist:
			return {EPDServiceTab::Quest, EPDServiceTab::CoreCraft, EPDServiceTab::Upgrade};
		case EPDServiceNPCRole::Supplier:
		case EPDServiceNPCRole::FurnitureMerchant:
		default:
			return {EPDServiceTab::Trade};
		}
	}

	TArray<const TCHAR*> GetTabLineKeys(const EPDServiceNPCRole Role, const EPDServiceTab Tab)
	{
		switch (Role)
		{
		case EPDServiceNPCRole::Blacksmith:
			if (Tab == EPDServiceTab::Trade) return {TEXT("Service.Blacksmith.Trade1"), TEXT("Service.Blacksmith.Trade2")};
			if (Tab == EPDServiceTab::Craft) return {TEXT("Service.Blacksmith.Craft1"), TEXT("Service.Blacksmith.Craft2")};
			return {};
		case EPDServiceNPCRole::CoreSpecialist:
			if (Tab == EPDServiceTab::CoreCraft) return {TEXT("Service.Core.Craft1")};
			if (Tab == EPDServiceTab::Upgrade) return {TEXT("Service.Core.Upgrade1"), TEXT("Service.Core.Upgrade2")};
			return {};
		case EPDServiceNPCRole::FurnitureMerchant:
			return Tab == EPDServiceTab::Trade ? TArray<const TCHAR*>{TEXT("Service.Furniture.Trade1"), TEXT("Service.Furniture.Trade2")} : TArray<const TCHAR*>();
		case EPDServiceNPCRole::Supplier:
		default:
			return Tab == EPDServiceTab::Trade ? TArray<const TCHAR*>{TEXT("Service.Supplier.Trade1")} : TArray<const TCHAR*>();
		}
	}

	void ConfigureScreen(UPDNPCTradeWidget& Screen, const APDServiceNPC& NPC)
	{
		const EPDServiceNPCRole Role = NPC.GetServiceRole();
		Screen.SetServiceTitle(UPDInteractionPromptWidget::Text(APDServiceNPC::GetNameKey(Role)));
		const TArray<EPDServiceTab> Tabs = GetTabs(Role);
		for (const EPDServiceTab Tab : Tabs)
		{
			TArray<FText> Lines;
			for (const TCHAR* Key : GetTabLineKeys(Role, Tab))
			{
				Lines.Add(UPDInteractionPromptWidget::Text(Key));
			}
			Screen.SetTabLines(Tab, MoveTemp(Lines));
		}
		Screen.SetServiceTabs(Tabs);
	}

	bool MakeQuestSnapshot(const APDServiceNPC& NPC, FPDQuestSnapshot& OutSnapshot)
	{
		const FPDQuestDefinition* Row = NPC.GetQuest().GetRow<FPDQuestDefinition>(TEXT("PDServiceNPCUI"));
		if (!Row)
		{
			return false;
		}
		OutSnapshot = FPDQuestSnapshot();
		OutSnapshot.Definition = *Row;
		return true;
	}

	FName GetShopId(const APDServiceNPC& NPC)
	{
		const FString Role = StaticEnum<EPDServiceNPCRole>()->GetNameStringByValue(static_cast<int64>(NPC.GetServiceRole()));
		return FName(*(TEXT("Service.") + Role));
	}

	FPDTradeSnapshot MakeSellPreview(const UPDInventoryComponent& Inventory, const APDServiceNPC& NPC, const int64 Revision, const UObject* WorldContext)
	{
		FPDTradeSnapshot Snapshot;
		Snapshot.ShopId = GetShopId(NPC);
		Snapshot.ShopName = UPDInteractionPromptWidget::Text(APDServiceNPC::GetNameKey(NPC.GetServiceRole()));
		Snapshot.Revision = Revision;
		Snapshot.bPreviewOnly = true;
		// 가방·배낭과 창고의 묶음을 모두 팔 수 있다(창고는 NPC 창을 쓰는 동안 함께 보인다).
		for (const bool bStash : {false, true})
		{
			for (const FPDItemContainerEntry& Entry : bStash ? Inventory.GetStash().GetEntries() : Inventory.GetContainer().GetEntries())
			{
				const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(WorldContext, Entry.Item);
				FPDTradeItem& Stack = Snapshot.SellableStacks.AddDefaulted_GetRef();
				Stack.EntryId = UPDTradeInventoryPanel::MakeStackId(Entry.Item, Entry.SlotIndex, bStash);
				Stack.ItemId = Entry.Item.ItemId.GetTagName();
				Stack.DisplayName = PDInventoryUI::GetDisplayName(Definition, Entry.Item);
				Stack.Description = UPDTradeViewModel::Text(TEXT("Sell.PricePending"));
				Stack.Icon = Definition ? TSoftObjectPtr<UTexture2D>(Definition->Icon.Get()) : nullptr;
				Stack.AvailableQuantity = FMath::Max(Entry.Item.Quantity, 1);
				// 판매 칸을 가방과 같은 타일로 그린다.
				Stack.Item = Entry.Item;
			}
		}
		return Snapshot;
	}

	void ConnectInventory(UPDNPCTradeWidget& Screen, UPDTradeInventoryPanel& Panel, const APDServiceNPC& NPC)
	{
		const TWeakObjectPtr<UPDNPCTradeWidget> WeakScreen(&Screen);
		const TWeakObjectPtr<const APDServiceNPC> WeakNPC(&NPC);
		Panel.OnStackChosen.AddWeakLambda(&Screen, [WeakScreen](const FName StackId, const int32 Quantity)
		{
			if (UPDNPCTradeWidget* Target = WeakScreen.Get()) Target->SellFromInventory(StackId, Quantity);
		});
		Panel.OnInventoryChanged.AddWeakLambda(&Screen, [WeakScreen, WeakNPC](const UPDInventoryComponent& Inventory)
		{
			UPDNPCTradeWidget* Target = WeakScreen.Get();
			const APDServiceNPC* Owner = WeakNPC.Get();
			UPDTradeViewModel* Model = Target ? Target->ViewModel.Get() : nullptr;
			if (!Owner || !Model)
			{
				return;
			}
			// 같은 상점의 판매 칸은 묶음이 남아 있는 한 유지된다(뷰모델이 사라진 묶음만 뺀다).
			const bool bSameShop = Model->bSnapshotKnown && Model->Snapshot.ShopId == GetShopId(*Owner);
			Model->SetSnapshot(MakeSellPreview(Inventory, *Owner, bSameShop ? Model->Snapshot.Revision + 1 : 1, Target));
		});
		// 판매 칸에서 끈 것을 가방·창고에 놓으면 판매에서 뺀다.
		Panel.OnSaleReturned.AddWeakLambda(&Screen, [WeakScreen](const FName StackId)
		{
			if (UPDNPCTradeWidget* Target = WeakScreen.Get()) Target->ReturnSaleToInventory(StackId);
		});
		// 판매 칸에 올린 수량만큼 가방·창고에서 빠져 보이게 한다.
		Panel.SetTradeViewModel(Screen.ViewModel);
		Screen.SetInventoryWidget(&Panel);
	}
}
