// Copyright PADO. All Rights Reserved.

#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"

#include "Engine/Texture2D.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/NPC/Quest/PDQuestDefinition.h"
#include "UI/NPC/Quest/PDQuestSnapshot.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDTradeInventoryPanel.h"
#include "UI/PDUILog.h"
#include "UI/PDUISettings.h"

namespace PDServiceNPCUI
{
	TArray<EPDServiceTab> GetTabs(const FPDNPCData& Data)
	{
		TArray<EPDServiceTab> Tabs;
		for (const EPDNPCService Service : Data.Services)
		{
			switch (Service)
			{
			case EPDNPCService::Buy:
			case EPDNPCService::Sell:
				Tabs.AddUnique(EPDServiceTab::Trade);
				break;
			case EPDNPCService::Craft:
				Tabs.AddUnique(EPDServiceTab::Craft);
				break;
			case EPDNPCService::CoreCraft:
				Tabs.AddUnique(EPDServiceTab::CoreCraft);
				break;
			case EPDNPCService::Research:
				Tabs.AddUnique(EPDServiceTab::Upgrade);
				break;
			}
		}
		if (!Data.Quests.IsEmpty())
		{
			Tabs.AddUnique(EPDServiceTab::Quest);
		}
		return Tabs;
	}

	TArray<EPDServiceTab> GetTabs(const APDServiceNPC& NPC)
	{
		if (const FPDNPCData* Data = NPC.GetData())
		{
			TArray<EPDServiceTab> Tabs = GetTabs(*Data);
			if (!Tabs.IsEmpty())
			{
				return Tabs;
			}
		}
		UE_LOG(LogPDUI, Warning, TEXT("Service NPC %s has no NPC data row or services. Showing the trade tab only."), *GetNameSafe(&NPC));
		return {EPDServiceTab::Trade};
	}

	TArray<const TCHAR*> GetTabLineKeys(const EPDServiceNPCRole Role, const EPDServiceTab Tab)
	{
		switch (Role)
		{
		case EPDServiceNPCRole::Blacksmith:
			return Tab == EPDServiceTab::Craft ? TArray<const TCHAR*>{TEXT("Service.Blacksmith.Craft1"), TEXT("Service.Blacksmith.Craft2")} : TArray<const TCHAR*>();
		case EPDServiceNPCRole::CoreSpecialist:
			if (Tab == EPDServiceTab::CoreCraft) return {TEXT("Service.Core.Craft1")};
			if (Tab == EPDServiceTab::Upgrade) return {TEXT("Service.Core.Upgrade1"), TEXT("Service.Core.Upgrade2")};
			return {};
		case EPDServiceNPCRole::Supplier:
		default:
			return Tab == EPDServiceTab::Trade ? TArray<const TCHAR*>{TEXT("Service.Supplier.Trade1"), TEXT("Service.Supplier.Trade2")} : TArray<const TCHAR*>();
		}
	}

	void ConfigureScreen(UPDNPCTradeWidget& Screen, const APDServiceNPC& NPC)
	{
		const EPDServiceNPCRole Role = NPC.GetServiceRole();
		Screen.SetServiceTitle(NPC.GetNameTag());
		const TArray<EPDServiceTab> Tabs = GetTabs(NPC);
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
		// NPC를 열면 대화 화면부터 보인다.
		Screen.SetGreeting(GetGreeting(NPC));
		Screen.ShowDialog();
		// Keep every entry point (including preview captures) on the same owned
		// inventory/stash view instead of the snapshot-only fallback sell list.
		UPDTradeInventoryPanel* Panel = Tabs.Contains(EPDServiceTab::Trade) && Screen.GetOwningPlayer()
			? CreateWidget<UPDTradeInventoryPanel>(Screen.GetOwningPlayer(), UPDTradeInventoryPanel::StaticClass()) : nullptr;
		if (Panel) ConnectInventory(Screen, *Panel, NPC);
		else Screen.SetInventoryWidget(nullptr);
		// Attaching the panel may publish a provisional owned-item snapshot. Bind
		// the real shop last so that preview cannot replace its cached offers.
		Screen.BindNPCService(NPC);
		if (NPC.ActorHasTag(TEXT("PD.Station.MenuService")) && !Tabs.IsEmpty()) Screen.ShowServiceTab(Tabs[0]);
	}

	FText GetGreeting(const APDServiceNPC& NPC)
	{
		// 인사는 NPC 행마다 ST_NPC의 Greeting.<행 이름>이고, 없으면 공통 인사다. 대사는 PM이 정할 때까지 임시 문구다.
		const FPDNPCData* Data = NPC.GetData();
		const FText Fallback = UPDInteractionPromptWidget::Text(TEXT("Greeting.Default"));
		if (!Data)
		{
			return Fallback;
		}
		const FString Key = TEXT("Greeting.") + NPC.GetDataHandle().RowName.ToString();
		FString Source;
		const FStringTableConstPtr Table = FStringTableRegistry::Get().FindStringTable(UPDInteractionPromptWidget::GetTableId());
		return Table.IsValid() && Table->GetSourceString(Key, Source) ? UPDInteractionPromptWidget::Text(*Key) : Fallback;
	}

	const FPDQuestDefinition* FindFirstQuest(const APDServiceNPC& NPC)
	{
		const FPDNPCData* Data = NPC.GetData();
		// 의뢰 표의 이름·설명은 ST_NPCQuest를 가리킨다. 표를 처음 불러오기 전에 문구표를 먼저 불러 두어야
		// 표의 문구가 빈 항목(MISSING STRING TABLE ENTRY)으로 읽히지 않는다.
		UPDQuestViewModel::Text(TEXT("Goal.Format"));
		const UDataTable* Quests = Data ? GetDefault<UPDUISettings>()->LoadNPCQuestTable() : nullptr;
		if (!Quests)
		{
			return nullptr;
		}
		for (const FName QuestId : Data->Quests)
		{
			if (const FPDQuestDefinition* Row = Quests->FindRow<FPDQuestDefinition>(QuestId, TEXT("PDServiceNPCUI"), false))
			{
				return Row;
			}
		}
		return nullptr;
	}

	bool MakeQuestSnapshot(const APDServiceNPC& NPC, FPDQuestSnapshot& OutSnapshot)
	{
		const FPDQuestDefinition* Row = FindFirstQuest(NPC);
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

	FText GetItemUnlockText(const FPDServiceItemData& Item, const UDataTable* Quests)
	{
		TArray<FText> Titles;
		if (Quests) for (const FName Id : Quests->GetRowNames())
		{
			const auto* Quest = Quests->FindRow<FPDServiceQuestData>(Id, TEXT("Catalog unlock"), false);
			if (Quest && Quest->UnlockItems.Contains(Item.ItemId.GetTagName()))
				Titles.Add(UPDServiceViewModel::Text(*Quest->TitleKey.ToString()));
		}
		return Titles.IsEmpty() ? UPDServiceViewModel::Text(TEXT("Reject.Locked"))
			: FText::Format(UPDServiceViewModel::Text(TEXT("Craft.UnlockBy")), FText::Join(UPDServiceViewModel::Text(TEXT("Quest.Or")), Titles));
	}

	FPDTradeSnapshot MakeSellPreview(const UPDInventoryComponent& Inventory, const APDServiceNPC& NPC, const int64 Revision, const UObject* WorldContext)
	{
		FPDTradeSnapshot Snapshot;
		Snapshot.ShopId = GetShopId(NPC);
		Snapshot.ShopName = NPC.GetNameTag();
		Snapshot.Revision = Revision;
		Snapshot.bPreviewOnly = true;
		// 가방·배낭과 창고의 묶음을 모두 팔 수 있다(창고는 NPC 창을 쓰는 동안 함께 보인다).
		for (const bool bStash : {false, true})
		{
			for (const FPDItemContainerEntry& Entry : bStash ? Inventory.GetStash().GetEntries() : Inventory.GetContainer().GetEntries())
			{
				const UPDItemDefinition* Definition = PDInventoryUI::FindDefinition(WorldContext, Entry.Item);
				FPDTradeItem& Stack = Snapshot.SellableStacks.AddDefaulted_GetRef();
				Stack.EntryId = PDInventoryViewData::MakeStackId(Entry.Item, Entry.SlotIndex, bStash);
				Stack.ItemId = Entry.Item.ItemId.GetTagName();
				Stack.DisplayName = PDInventoryUI::GetDisplayName(Definition, Entry.Item);
				Stack.Description = UPDTradeViewModel::Text(TEXT("Sell.PricePending"));
				Stack.Icon = Definition ? Definition->Icon : nullptr;
				Stack.AvailableQuantity = FMath::Max(Entry.Item.Quantity, 1);
				// 판매 칸을 가방과 같은 타일로 그린다.
				Stack.Item = Entry.Item;
			}
		}
		return Snapshot;
	}

	bool CanSubmitQuest(const FPDServiceQuestData& Quest, const UPDInventoryComponent* Inventory,const UPDServiceComponent* Service,FName QuestId)
	{
		if(!Quest.Objectives.IsEmpty() && (!Service || !Service->AreQuestGoalsMet(QuestId))) return false;
		const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
		if (!Catalog) return false;
		const auto Defined = [Catalog](FName Id, FGameplayTag& OutTag)
		{
			OutTag = FGameplayTag::RequestGameplayTag(Id, false);
			return OutTag.IsValid() && Catalog->FindDefinition(OutTag);
		};
		for (const FPDServiceQuestItem& Item : Quest.Materials)
		{
			FGameplayTag Tag;
			if (!Defined(Item.ItemId, Tag) || static_cast<int64>(Inventory->CountByItemId(Tag)) + Inventory->CountInStash(Tag) < Item.Count) return false;
		}
		for (const FPDServiceQuestItem& Item : Quest.Rewards)
		{
			FGameplayTag Tag;
			if (!Defined(Item.ItemId, Tag)) return false;
		}
		for (const FName Item : Quest.UnlockItems)
		{
			if (!FGameplayTag::RequestGameplayTag(Item, false).IsValid()) return false;
		}
		return true;
	}

	EPDQuestMarker GetQuestMarker(const APDServiceNPC& NPC, const UPDServiceComponent& Service, const UPDInventoryComponent* Inventory)
	{
		const FPDNPCData* Data = NPC.GetData();
		const UDataTable* Quests = Service.GetServiceQuests();
		if (!Data || !Quests) return EPDQuestMarker::None;
		const FPDServiceRuntimeState& State = Service.GetRuntimeState();
		EPDQuestMarker Marker = EPDQuestMarker::None;
		for (const FName Id : Data->Quests)
		{
			const FPDServiceQuestData* Quest = Quests->FindRow<FPDServiceQuestData>(Id, TEXT("Quest marker"), false);
			if (!Quest || (Quest->bAutoAccept && Quest->Objectives.IsEmpty()) || State.CompletedQuests.Contains(Id)) continue;
			if (State.AcceptedQuests.Contains(Id))
			{
				if (CanSubmitQuest(*Quest, Inventory,&Service,Id)) return EPDQuestMarker::Ready;
			}
			else if (Service.HasQuestPrerequisite(*Quest))
			{
				Marker = EPDQuestMarker::Available;
			}
		}
		return Marker;
	}

	void ConnectInventory(UPDNPCTradeWidget& Screen, UPDTradeInventoryPanel& Panel, const APDServiceNPC& NPC)
	{
		Panel.SetDirectSelectionMode(PDNPCDesigner::FindWidget(&Screen, TEXT("TradeCombinedBody")) != nullptr);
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
			if (Target->RefreshServiceTrade()) return;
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
