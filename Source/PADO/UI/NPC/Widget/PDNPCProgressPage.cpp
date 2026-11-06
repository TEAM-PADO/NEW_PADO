#include "UI/NPC/Widget/PDNPCServicePages.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/NPC/Widget/PDNPCServiceItemWidget.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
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

void UPDNPCQuestPage::Refresh()
{
	UPDServiceTradeBinding* Binding = GetServiceBinding();
	if (!Binding || Screen().IsDialogShown() || Screen().GetActiveTab() != EPDServiceTab::Quest) return;

	using namespace PDNPCProgressPage;
	UUserWidget* View = MountView(Screen().QuestViewClass);
	if (!View) return;
	const auto Find = [View](const TCHAR* Name) { return View->GetWidgetFromName(Name); };
	auto* List = Cast<UVerticalBox>(Find(TEXT("QuestList")));
	auto* Materials = Cast<UVerticalBox>(Find(TEXT("QuestMaterials")));
	auto* Rewards = Cast<UVerticalBox>(Find(TEXT("QuestRewards")));
	auto* Action = Cast<UPDButtonBase>(Find(TEXT("QuestAction")));
	auto* MaterialSlots = Cast<UPanelWidget>(Find(TEXT("QuestMaterialSlots")));
	auto* RewardSlots = Cast<UPanelWidget>(Find(TEXT("QuestRewardSlots")));
	auto* UnlockSlots = Cast<UPanelWidget>(Find(TEXT("QuestUnlockSlots")));
	const auto Label = [Find](const TCHAR* Name, FText Value) {
		if (auto* Block = Cast<UCommonTextBlock>(Find(Name))) {
			Block->SetText(Value); Block->SetVisibility(Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
	};
	if (!List || !Materials || !Rewards || !Action) return;
	if (auto* Back = Cast<UPDButtonBase>(Find(TEXT("QuestBack"))); Back && BoundQuestBack.Get() != Back)
	{
		BoundQuestBack = Back;
		Back->OnClicked().AddWeakLambda(this, [this] { Screen().ShowDialog(); });
	}
	List->ClearChildren(); Materials->ClearChildren(); Rewards->ClearChildren();
	for (UPanelWidget* Slots : {MaterialSlots, RewardSlots, UnlockSlots}) if (Slots) Slots->ClearChildren();
	Action->SetVisibility(ESlateVisibility::Collapsed);
	for (const TCHAR* Name : {TEXT("QuestTitle"),TEXT("QuestDialogue"),TEXT("QuestAutomatic"),TEXT("QuestPrerequisites"),TEXT("QuestNotice")}) Label(Name,FText::GetEmpty());
	UPDServiceComponent* Service = Binding->GetService();
	const APDServiceNPC* NPC = Binding->GetNPC();
	const UDataTable* Table = Service ? Service->GetServiceQuests() : nullptr;
	const FPDNPCData* NPCData = NPC ? NPC->GetData() : nullptr;
	UPDInventoryComponent* Inventory = Binding->GetInventory();
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	if (!Table || !NPCData) { Label(TEXT("QuestNotice"), UPDServiceViewModel::Text(TEXT("Progress.Unavailable"))); return; }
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
	if (bSelectedQuestWasAccepted && State.CompletedQuests.Contains(SelectedServiceQuest)) CompletedPresentation = SelectedServiceQuest;
	TArray<FName> Ids = NPCData->Quests;
	const bool bStationCatalog = PDNPCDesigner::FindWidget(&Screen(), TEXT("StationCatalogLayout")) != nullptr;
	Ids.RemoveAll([&](FName Id)
	{
		const auto* Row = Table->FindRow<FPDServiceQuestData>(Id, TEXT("Available NPC quests"), false);
		return !Row || State.CompletedQuests.Contains(Id)
			|| (!bStationCatalog && !State.AcceptedQuests.Contains(Id) && !Service->HasQuestPrerequisite(*Row));
	});
	Ids.StableSort([&](FName A, FName B) { return Rank(A) < Rank(B); });
	if (CompletedPresentation.IsNone() && !Ids.Contains(SelectedServiceQuest)) SelectedServiceQuest = Ids.IsEmpty() ? NAME_None : Ids[0];
	if (UWidget* Host = Find(TEXT("QuestListHost"))) Host->SetVisibility(Ids.Num() > 1 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

	for (FName Id : Ids)
	{
		const FPDServiceQuestData* Quest = Table->FindRow<FPDServiceQuestData>(Id, TEXT("Quest UI"), false);
		if (!Quest) continue;
		const TCHAR* StateKey = State.CompletedQuests.Contains(Id) ? TEXT("Quest.Completed") : Quest->bAutoAccept ? TEXT("Quest.Automatic") :
			!Service->HasQuestPrerequisite(*Quest) ? TEXT("Quest.Locked") : State.AcceptedQuests.Contains(Id) ? (CanSubmit(*Quest) ? TEXT("Quest.Ready") : TEXT("Quest.Accepted")) : TEXT("Quest.Available");
		UPDButtonBase* Button = AddListEntry(List,
			FText::Format(UPDServiceViewModel::Text(TEXT("Quest.ListRow")), Text(Quest->TitleKey), UPDServiceViewModel::Text(StateKey)),
			FText::GetEmpty(), [this, Id] { CompletedPresentation = NAME_None; SelectedServiceQuest = Id; bSelectedQuestWasAccepted = false; Refresh(); NotifyPresentationChanged(); },
			!State.CompletedQuests.Contains(Id) && !Service->HasQuestPrerequisite(*Quest), State.CompletedQuests.Contains(Id));
		if (Button)
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
			Button->SetIsSelected(Id == SelectedServiceQuest, false);
			Button->SetIsEnabled(!Screen().IsBusy());
		}
	}
	const FPDServiceQuestData* Quest = SelectedServiceQuest.IsNone() ? nullptr : Table->FindRow<FPDServiceQuestData>(SelectedServiceQuest, TEXT("Quest UI"), false);
	if (!Quest)
	{
		Label(TEXT("QuestDialogue"), NSLOCTEXT("PADO.NPC", "NoCurrentQuest", "지금 맡길 일이 없어."));
		Label(TEXT("QuestNotice"), NSLOCTEXT("PADO.NPC", "NoAvailableQuest", "가능한 의뢰가 없습니다"));
		for (const TCHAR* Section : {TEXT("QuestMaterialSection"), TEXT("QuestRewardSection"), TEXT("QuestUnlockSection")})
			if (UWidget* Widget = Find(Section)) Widget->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	const bool bCompleted = State.CompletedQuests.Contains(SelectedServiceQuest);
	const bool bAccepted = State.AcceptedQuests.Contains(SelectedServiceQuest);
	bSelectedQuestWasAccepted = bAccepted && !bCompleted;
	Label(TEXT("QuestTitle"), Text(Quest->TitleKey));
	Label(TEXT("QuestDialogue"), Text(bCompleted ? Quest->CompleteLineKey : Quest->AcceptLineKey));
	if (Quest->bAutoAccept) Label(TEXT("QuestAutomatic"), UPDServiceViewModel::Text(TEXT("Quest.BossManaged")));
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
		Label(TEXT("QuestPrerequisites"), FText::Format(UPDServiceViewModel::Text(TEXT("Quest.Prerequisite")), FText::Join(UPDServiceViewModel::Text(TEXT("Quest.Or")), Groups)));
	}
	bool bDefinitions = Catalog != nullptr;
	for (const FPDServiceQuestItem& Item : Quest->Materials)
	{
		bDefinitions &= HasItem(Item.ItemId, Catalog);
		const auto* Definition = Catalog ? Catalog->FindDefinition(FGameplayTag::RequestGameplayTag(Item.ItemId, false)) : nullptr;
		const int64 Owned = static_cast<int64>(Count(Item.ItemId, Inventory, false)) + Count(Item.ItemId, Inventory, true);
		if (MaterialSlots && Definition)
		{
			const FText CountText = bAccepted || bCompleted
				? FText::Format(NSLOCTEXT("PADO.NPC", "ServiceOwnedRequired", "{0} / {1}"), FText::AsNumber(Owned), FText::AsNumber(Item.Count))
				: FText::AsNumber(Item.Count);
			const bool bMissing = bAccepted && !bCompleted && Owned < Item.Count;
			const FText Status = bMissing ? FText::Format(NSLOCTEXT("PADO.NPC", "ServiceItemShortage", "{0}개 부족"), FText::AsNumber(Item.Count - Owned)) : FText::GetEmpty();
			AddItemSlot(MaterialSlots, Definition, CountText, Status, bMissing);
		}
		else AddText(Materials, FText::Format(UPDServiceViewModel::Text(TEXT("Craft.Material")), ItemName(Item.ItemId, Catalog),
			FText::AsNumber(Count(Item.ItemId, Inventory, false)), FText::AsNumber(Count(Item.ItemId, Inventory, true)), FText::AsNumber(Item.Count)), false, false,
			static_cast<int64>(Count(Item.ItemId, Inventory, false)) + Count(Item.ItemId, Inventory, true) < Item.Count ? FName(TEXT("RowNegative")) : NAME_None);
	}
	for (const FPDServiceQuestItem& Item : Quest->Rewards)
	{
		bDefinitions &= HasItem(Item.ItemId, Catalog);
		const auto* Definition = Catalog ? Catalog->FindDefinition(FGameplayTag::RequestGameplayTag(Item.ItemId, false)) : nullptr;
		if (RewardSlots && Definition) AddItemSlot(RewardSlots, Definition, FText::AsNumber(Item.Count));
		else AddText(Rewards, FText::Format(UPDServiceViewModel::Text(TEXT("Quest.Reward")), ItemName(Item.ItemId, Catalog), FText::AsNumber(Item.Count)));
	}
	for (FName Item : Quest->UnlockItems)
	{
		bDefinitions &= FGameplayTag::RequestGameplayTag(Item, false).IsValid();
		const auto* Definition = Catalog ? Catalog->FindDefinition(FGameplayTag::RequestGameplayTag(Item, false)) : nullptr;
		if (UnlockSlots && Definition) AddItemSlot(UnlockSlots, Definition, FText::GetEmpty(), NSLOCTEXT("PADO.NPC", "ServiceUnlockPreview", "제작 해금"), false, !bCompleted);
		else AddText(Rewards, FText::Format(UPDServiceViewModel::Text(TEXT("Quest.Unlock")), ItemName(Item, Catalog)));
	}
	for (FName ServiceId : Quest->UnlockServices)
		AddText(Rewards, FText::Format(UPDServiceViewModel::Text(TEXT("Quest.Unlock")), UPDServiceViewModel::Text(*(TEXT("Service.") + ServiceId.ToString()))));
	for (const auto& Section : {TPair<FName, bool>(TEXT("QuestMaterialSection"), !bCompleted && !Quest->Materials.IsEmpty()),
		TPair<FName, bool>(TEXT("QuestRewardSection"), !Quest->Rewards.IsEmpty() || !Quest->UnlockServices.IsEmpty()),
		TPair<FName, bool>(TEXT("QuestUnlockSection"), !Quest->UnlockItems.IsEmpty())})
		if (UWidget* Widget = Find(*Section.Key.ToString())) Widget->SetVisibility(Section.Value ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (!bDefinitions && !bCompleted && !Quest->bAutoAccept) Label(TEXT("QuestNotice"), UPDServiceViewModel::Text(TEXT("Progress.Unavailable")));
	if (!Quest->bAutoAccept && !bCompleted)
	{
		if (bAccepted && !CanSubmit(*Quest)) Label(TEXT("QuestNotice"), UPDServiceViewModel::Text(TEXT("Reject.NotEnoughItems")));
		if (Screen().IsBusy()) Label(TEXT("QuestNotice"), UPDServiceViewModel::Text(TEXT("Status.Pending")));
		if (Screen().IsServiceLocked()) Label(TEXT("QuestNotice"), UPDServiceViewModel::Text(TEXT("Reject.ReadyLocked")));
		UPDButtonBase* Button = Action;
		Button->SetVisibility(ESlateVisibility::Visible);
		if (BoundQuestAction.Get() != Button)
		{
			BoundQuestAction = Button;
			Button->OnClicked().AddWeakLambda(this, [this] {
				if (!GetServiceBinding() || Screen().IsBusy() || Screen().IsServiceLocked()) return;
				const UPDServiceComponent* Current = GetServiceBinding()->GetService();
				const bool bAccepted = Current && Current->GetRuntimeState().AcceptedQuests.Contains(SelectedServiceQuest);
				GetServiceBinding()->RequestProgress(bAccepted ? EPDServiceType::QuestSubmit : EPDServiceType::QuestAccept,SelectedServiceQuest);
			});
		}
		if (Button)
		{
			Button->SetButtonText(UPDServiceViewModel::Text(bAccepted ? TEXT("Quest.Submit") : TEXT("Quest.Accept")));
			Button->SetIsEnabled(!Screen().IsBusy() && !Screen().IsServiceLocked() && Service->HasQuestPrerequisite(*Quest) && (!bAccepted || CanSubmit(*Quest)));
		}
	}

}
