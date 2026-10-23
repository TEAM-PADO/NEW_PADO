#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/VerticalBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "NPC/PDServiceNPC.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"

namespace PDNPCProgressPage
{
	/** 의뢰 목록 칸의 폭이다. 오른쪽 상세가 나머지를 쓴다. */
	constexpr float QuestListWidth = 340.f;
	FText Text(FName Key) { return UPDServiceViewModel::Text(*Key.ToString()); }
	FText ItemName(FName Id, const UPDItemCatalog* Catalog)
	{
		const UPDItemDefinition* Definition = Catalog ? Catalog->FindDefinition(FGameplayTag::RequestGameplayTag(Id, false)) : nullptr;
		return Definition ? Definition->DisplayName : UPDServiceViewModel::Text(*(TEXT("Item.") + Id.ToString()));
	}
	bool HasItem(FName Id, const UPDItemCatalog* Catalog)
	{
		return Catalog && Catalog->FindDefinition(FGameplayTag::RequestGameplayTag(Id, false));
	}
	int32 Count(FName Id, const UPDInventoryComponent* Inventory, bool bStash)
	{
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Id, false);
		return !Inventory || !Tag.IsValid() ? 0 : bStash ? Inventory->CountInStash(Tag) : Inventory->CountByItemId(Tag);
	}
}

void UPDNPCTradeWidget::BuildQuestPage()
{
	using namespace PDNPCProgressPage;
	PendingPage->ClearChildren();
	UPDServiceComponent* Service = ServiceBinding->GetService();
	const APDServiceNPC* NPC = ServiceBinding->GetNPC();
	const UDataTable* Table = Service ? Service->GetServiceQuests() : nullptr;
	const FPDNPCData* NPCData = NPC ? NPC->GetData() : nullptr;
	UPDInventoryComponent* Inventory = ServiceBinding->GetInventory();
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	if (!Table || !NPCData) { AddText(PendingPage, UPDServiceViewModel::Text(TEXT("Progress.Unavailable"))); return; }
	const FPDServiceRuntimeState& State = Service->GetRuntimeState();
	const auto CanSubmit = [Inventory](const FPDServiceQuestData& Quest) { return PDServiceNPCUI::CanSubmitQuest(Quest, Inventory); };
	const auto Rank = [&](FName Id)
	{
		const FPDServiceQuestData* Quest = Table->FindRow<FPDServiceQuestData>(Id, TEXT("Quest UI"), false);
		if (!Quest) return 5;
		if (State.CompletedQuests.Contains(Id)) return 4;
		if (Quest->bAutoAccept || !Service->HasQuestPrerequisite(*Quest)) return 3;
		if (State.AcceptedQuests.Contains(Id)) return CanSubmit(*Quest) ? 0 : 2;
		return 1;
	};
	TArray<FName> Ids = NPCData->Quests;
	Ids.StableSort([&](FName A, FName B) { return Rank(A) < Rank(B); });
	if (!Ids.Contains(SelectedServiceQuest)) SelectedServiceQuest = Ids.IsEmpty() ? NAME_None : Ids[0];

	// 왼쪽은 폭이 고정된 의뢰 목록, 오른쪽은 고른 의뢰의 상세다(UI 문서 §7).
	UHorizontalBox* Columns = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("QuestColumns"));
	PendingPage->AddChildToVerticalBox(Columns);
	USizeBox* ListSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("QuestListHost"));
	ListSize->SetWidthOverride(QuestListWidth);
	Columns->AddChildToHorizontalBox(ListSize)->SetPadding(FMargin(0, 0, 24, 0));
	UVerticalBox* List = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("QuestList"));
	ListSize->AddChild(List);
	UVerticalBox* Detail = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("QuestDetail"));
	Columns->AddChildToHorizontalBox(Detail)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	for (FName Id : Ids)
	{
		const FPDServiceQuestData* Quest = Table->FindRow<FPDServiceQuestData>(Id, TEXT("Quest UI"), false);
		if (!Quest) continue;
		const TCHAR* StateKey = State.CompletedQuests.Contains(Id) ? TEXT("Quest.Completed") : Quest->bAutoAccept ? TEXT("Quest.Automatic") :
			!Service->HasQuestPrerequisite(*Quest) ? TEXT("Quest.Locked") : State.AcceptedQuests.Contains(Id) ? (CanSubmit(*Quest) ? TEXT("Quest.Ready") : TEXT("Quest.Accepted")) : TEXT("Quest.Available");
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		List->AddChildToVerticalBox(Row)->SetPadding(FMargin(0, 0, 0, 6));
		UPDButtonBase* Button = AddButton(Row, TEXT("Tab.Quest"), [this, Id] { SelectedServiceQuest = Id; Render(); });
		if (Button)
		{
			// 목록 버튼은 모두 목록 폭에 맞춘다.
			if (auto* ButtonSlot = Cast<UHorizontalBoxSlot>(Button->Slot))
			{
				ButtonSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				ButtonSlot->SetPadding(FMargin(0));
			}
			Button->SetButtonText(FText::Format(UPDServiceViewModel::Text(TEXT("Quest.ListRow")), Text(Quest->TitleKey), UPDServiceViewModel::Text(StateKey)));
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
			Button->SetIsSelected(Id == SelectedServiceQuest, false);
			Button->SetIsEnabled(!IsBusy());
		}
	}
	const FPDServiceQuestData* Quest = Table->FindRow<FPDServiceQuestData>(SelectedServiceQuest, TEXT("Quest UI"), false);
	if (!Quest) return;
	const bool bCompleted = State.CompletedQuests.Contains(SelectedServiceQuest);
	const bool bAccepted = State.AcceptedQuests.Contains(SelectedServiceQuest);
	AddText(Detail, Text(Quest->TitleKey), false, true);
	AddText(Detail, Text(bCompleted ? Quest->CompleteLineKey : Quest->AcceptLineKey));
	if (Quest->bAutoAccept) AddText(Detail, UPDServiceViewModel::Text(TEXT("Quest.BossManaged")), true);
	if (!Quest->Prerequisites.IsEmpty())
	{
		// "A 그리고 B 또는 C 수락": `&` 묶음 안은 "그리고", 묶음 사이는 "또는"(`&`가 먼저 묶임).
		TArray<FText> Groups;
		for (const FPDServiceQuestPrerequisite& Group : Quest->Prerequisites)
		{
			TArray<FText> Names;
			for (const FPDServiceQuestRequirement& Requirement : Group.AllOf)
			{
				const FPDServiceQuestData* Previous = Table->FindRow<FPDServiceQuestData>(Requirement.QuestId, TEXT("Quest prerequisite"), false);
				if (!Previous) continue;
				Names.Add(Requirement.State == EPDServiceQuestState::Accepted
					? FText::Format(UPDServiceViewModel::Text(TEXT("Quest.RequirementAccepted")), Text(Previous->TitleKey)) : Text(Previous->TitleKey));
			}
			if (!Names.IsEmpty()) Groups.Add(FText::Join(UPDServiceViewModel::Text(TEXT("Quest.And")), Names));
		}
		AddText(Detail, FText::Format(UPDServiceViewModel::Text(TEXT("Quest.Prerequisite")), FText::Join(UPDServiceViewModel::Text(TEXT("Quest.Or")), Groups)), true);
	}
	bool bDefinitions = Catalog != nullptr;
	for (const FPDServiceQuestItem& Item : Quest->Materials)
	{
		bDefinitions &= HasItem(Item.ItemId, Catalog);
		AddText(Detail, FText::Format(UPDServiceViewModel::Text(TEXT("Craft.Material")), ItemName(Item.ItemId, Catalog),
			FText::AsNumber(Count(Item.ItemId, Inventory, false)), FText::AsNumber(Count(Item.ItemId, Inventory, true)), FText::AsNumber(Item.Count)), true);
	}
	for (const FPDServiceQuestItem& Item : Quest->Rewards)
	{
		bDefinitions &= HasItem(Item.ItemId, Catalog);
		AddText(Detail, FText::Format(UPDServiceViewModel::Text(TEXT("Quest.Reward")), ItemName(Item.ItemId, Catalog), FText::AsNumber(Item.Count)));
	}
	for (FName Item : Quest->UnlockItems)
	{
		bDefinitions &= FGameplayTag::RequestGameplayTag(Item, false).IsValid();
		AddText(Detail, FText::Format(UPDServiceViewModel::Text(TEXT("Quest.Unlock")), ItemName(Item, Catalog)));
	}
	for (FName ServiceId : Quest->UnlockServices)
		AddText(Detail, FText::Format(UPDServiceViewModel::Text(TEXT("Quest.Unlock")), UPDServiceViewModel::Text(*(TEXT("Service.") + ServiceId.ToString()))));
	if (!bDefinitions && !bCompleted && !Quest->bAutoAccept) AddText(Detail, UPDServiceViewModel::Text(TEXT("Progress.Unavailable")), true);
	if (!Quest->bAutoAccept && !bCompleted)
	{
		if (bServiceLocked) AddText(Detail, UPDServiceViewModel::Text(TEXT("Reject.ReadyLocked")), true);
		UHorizontalBox* Actions = WidgetTree->ConstructWidget<UHorizontalBox>();
		Detail->AddChildToVerticalBox(Actions)->SetPadding(FMargin(0, 6, 0, 6));
		const FName Id = SelectedServiceQuest;
		UPDButtonBase* Button = AddButton(Actions, TEXT("Tab.Quest"), [this, Id, bAccepted]
		{
			if (ServiceBinding) ServiceBinding->RequestProgress(bAccepted ? EPDServiceType::QuestSubmit : EPDServiceType::QuestAccept, Id);
		});
		if (Button)
		{
			Button->SetButtonText(UPDServiceViewModel::Text(bAccepted ? TEXT("Quest.Submit") : TEXT("Quest.Accept")));
			Button->SetIsEnabled(!IsBusy() && !bServiceLocked && Service->HasQuestPrerequisite(*Quest) && (!bAccepted || CanSubmit(*Quest)));
		}
	}
	AddText(Detail, UPDServiceViewModel::Text(TEXT("Status.RuntimeOnly")), true);
}
