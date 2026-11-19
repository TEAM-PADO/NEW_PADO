#include "UI/NPC/Widget/PDNPCServicePages.h"
#include "NPC/Service/PDQuestEvaluation.h"
#include "UI/Journal/PDJournalViewModel.h"
#include "UI/Journal/PDQuestPresentation.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "UI/PDUISubsystem.h"
#include "Engine/LocalPlayer.h"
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
#include "Misc/ScopeExit.h"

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

	FText PrerequisiteText(const UDataTable& Table, const FPDServiceQuestData& Quest)
	{
		TArray<FText> Groups;
		for (const FPDServiceQuestPrerequisite& Group : Quest.Prerequisites)
		{
			TArray<FText> Names;
			for (const FPDServiceQuestRequirement& Requirement : Group.AllOf)
			{
				const auto* Previous = Table.FindRow<FPDServiceQuestData>(Requirement.QuestId, TEXT("Quest prerequisite"), false);
				if (!Previous) continue;
				Names.Add(Requirement.State == EPDServiceQuestState::Accepted
					? FText::Format(Text(TEXT("Quest.RequirementAccepted")), Text(Previous->TitleKey)) : Text(Previous->TitleKey));
			}
			if (!Names.IsEmpty()) Groups.Add(FText::Join(Text(TEXT("Quest.And")), Names));
		}
		return Groups.IsEmpty() ? FText::GetEmpty()
			: FText::Format(Text(TEXT("Quest.Prerequisite")), FText::Join(Text(TEXT("Quest.Or")), Groups));
	}
}

void UPDNPCQuestPage::SelectQuest(FName Id)
{
	ResetSelection();
	SelectedServiceQuest = Id;
	if (const auto* Binding=GetServiceBinding()) if (const auto* Service=Binding->GetService())
		QuestFilter=Service->GetRuntimeState().CompletedQuests.Contains(Id)?2:Service->GetRuntimeState().AcceptedQuests.Contains(Id)?1:0;
	Refresh();
	NotifyPresentationChanged();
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
	BeginRows({List, Materials, Rewards, MaterialSlots, RewardSlots, UnlockSlots});
	ON_SCOPE_EXIT { EndRows(); };
	Action->SetVisibility(ESlateVisibility::Collapsed);
	for (const TCHAR* Name : {TEXT("QuestTitle"),TEXT("QuestDialogue"),TEXT("QuestBriefing"),TEXT("QuestAutomatic"),TEXT("QuestPrerequisites"),TEXT("QuestNotice")}) Label(Name,FText::GetEmpty());
	UPDServiceComponent* Service = Binding->GetService();
	const APDServiceNPC* NPC = Binding->GetNPC();
	const UDataTable* Table = Service ? Service->GetServiceQuests() : nullptr;
	const FPDNPCData* NPCData = NPC ? NPC->GetData() : nullptr;
	UPDInventoryComponent* Inventory = Binding->GetInventory();
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	if (!Table || !NPCData) { Label(TEXT("QuestNotice"), UPDServiceViewModel::Text(TEXT("Progress.Unavailable"))); return; }
	const FPDServiceRuntimeState& State = Service->GetRuntimeState();
	const bool bFiltered = Find(TEXT("QuestFilterAvailable")) != nullptr;
	if (QuestFilter==INDEX_NONE) QuestFilter=NPCData->Quests.ContainsByPredicate([&](FName Id){return State.AcceptedQuests.Contains(Id) && !State.CompletedQuests.Contains(Id);})?1:0;
	if (bFiltered && !SelectedServiceQuest.IsNone() && QuestFilter==0 && State.AcceptedQuests.Contains(SelectedServiceQuest)) QuestFilter=1;
	if (bFiltered && bSelectedQuestWasAccepted && State.CompletedQuests.Contains(SelectedServiceQuest)) QuestFilter=2;
	const TCHAR* FilterNames[]={TEXT("QuestFilterAvailable"),TEXT("QuestFilterActive"),TEXT("QuestFilterCompleted")};
	for (int32 Index=0;bFiltered && Index<3;++Index)
		if (auto* Button=Cast<UPDButtonBase>(Find(FilterNames[Index])))
		{
			if (BoundFilterView.Get()!=View) Button->OnClicked().AddWeakLambda(this,[this,Index]
			{
				if (Screen().IsBusy()) return;
				ResetSelection();QuestFilter=Index;Refresh();NotifyPresentationChanged();
			});
			Button->SetIsSelectable(true);Button->SetIsSelected(QuestFilter==Index,false);Button->SetIsEnabled(!Screen().IsBusy());
		}
	if(bFiltered) BoundFilterView=View;
	const bool bStationQuestView = PDNPCDesigner::FindWidget(&Screen(), TEXT("StationCatalogLayout")) != nullptr;
	TMap<FName, FPDQuestEvaluation> Evaluations;
	const auto Evaluate = [&](FName Id) -> const FPDQuestEvaluation&
	{
		if (const auto* Known=Evaluations.Find(Id)) return *Known;
		return Evaluations.Add(Id,Service->EvaluateQuest(Id));
	};
	const auto IsReady = [&](FName Id,const FPDServiceQuestData&) { return Evaluate(Id).bCanSubmit; };
	const auto Rank = [&](FName Id)
	{
		const FPDServiceQuestData* Quest = Table->FindRow<FPDServiceQuestData>(Id, TEXT("Quest UI"), false);
		if (!Quest) return 5;
		if (State.CompletedQuests.Contains(Id)) return 4;
		if ((Quest->bAutoAccept && Quest->Objectives.IsEmpty()) || (!State.AcceptedQuests.Contains(Id) && !Service->HasQuestPrerequisite(*Quest))) return 3;
		if (State.AcceptedQuests.Contains(Id)) return IsReady(Id,*Quest) ? 0 : 2;
		return 1;
	};
	if (bSelectedQuestWasAccepted && State.CompletedQuests.Contains(SelectedServiceQuest)) CompletedPresentation = SelectedServiceQuest;
	TArray<FName> Ids = NPCData->Quests;
	Ids.RemoveAll([&](FName Id)
	{
		const auto* Row = Table->FindRow<FPDServiceQuestData>(Id, TEXT("Available NPC quests"), false);
		if(bFiltered)
		{
			if(!Row) return true;
			if(QuestFilter==2) return !State.CompletedQuests.Contains(Id);
			if(State.CompletedQuests.Contains(Id)) return true;
			if(QuestFilter==1) return !State.AcceptedQuests.Contains(Id);
			return State.AcceptedQuests.Contains(Id) || !Service->HasQuestPrerequisite(*Row) || (Row->bAutoAccept && Row->Objectives.IsEmpty());
		}
		return !Row || State.CompletedQuests.Contains(Id)
			|| (!State.AcceptedQuests.Contains(Id) && !Service->HasQuestPrerequisite(*Row));
	});
	Ids.StableSort([&](FName A, FName B) { return Rank(A) < Rank(B); });
	if (CompletedPresentation.IsNone() && !Ids.Contains(SelectedServiceQuest)) SelectedServiceQuest = Ids.IsEmpty() ? NAME_None : Ids[0];
	if (UWidget* Host = Find(TEXT("QuestListHost"))) Host->SetVisibility(bFiltered || Ids.Num() > 1 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	Label(TEXT("QuestListEmpty"),Ids.IsEmpty()?NSLOCTEXT("PADO.NPC","EmptyQuestFilter","해당하는 의뢰가 없습니다"):FText::GetEmpty());
	FText LockedQuestNotice;
	if (bStationQuestView && (Ids.IsEmpty() || (bFiltered && QuestFilter==2)))
	{
		for (FName Id : NPCData->Quests)
		{
			const auto* Row = Table->FindRow<FPDServiceQuestData>(Id, TEXT("Next locked quest"), false);
			if (!Row || State.CompletedQuests.Contains(Id) || Service->HasQuestPrerequisite(*Row)) continue;
			LockedQuestNotice = FText::Format(NSLOCTEXT("PADO.NPC", "NextQuestLocked", "다음 의뢰 잠김 · {0}\n{1}"),
				Text(Row->TitleKey), PrerequisiteText(*Table, *Row));
			break;
		}
	}

	for (FName Id : Ids)
	{
		const FPDServiceQuestData* Quest = Table->FindRow<FPDServiceQuestData>(Id, TEXT("Quest UI"), false);
		if (!Quest) continue;
		const TCHAR* StateKey = State.CompletedQuests.Contains(Id) ? TEXT("Quest.Completed") : (Quest->bAutoAccept && Quest->Objectives.IsEmpty()) ? TEXT("Quest.Automatic") :
			!State.AcceptedQuests.Contains(Id) && !Service->HasQuestPrerequisite(*Quest) ? TEXT("Quest.Locked") : State.AcceptedQuests.Contains(Id) ? (IsReady(Id,*Quest) ? TEXT("Quest.Ready") : TEXT("Quest.Accepted")) : TEXT("Quest.Available");
		const auto& Status=Evaluate(Id);
		const FText StateText=Status.bAccepted && Status.bGoalsMet && !Status.bCanSubmit
			? NSLOCTEXT("PADO.Quest","GoalsMetState","목표 달성") : UPDServiceViewModel::Text(StateKey);
		UPDButtonBase* Button = AddListEntry(List,
			bFiltered ? Text(Quest->TitleKey) : FText::Format(UPDServiceViewModel::Text(TEXT("Quest.ListRow")), Text(Quest->TitleKey), StateText),
			FText::GetEmpty(), [this, Id] { SelectQuest(Id); },
				!State.CompletedQuests.Contains(Id) && !State.AcceptedQuests.Contains(Id) && !Service->HasQuestPrerequisite(*Quest), State.CompletedQuests.Contains(Id));
		if (Button)
		{
			Button->SetIsSelectable(true);
			Button->SetIsToggleable(true);
			Button->SetIsSelected(Id == SelectedServiceQuest, false);
			Button->SetIsEnabled(!Screen().IsBusy());
			if(bFiltered) Button->SetToolTipText(StateText);
		}
	}
	const FPDServiceQuestData* Quest = SelectedServiceQuest.IsNone() ? nullptr : Table->FindRow<FPDServiceQuestData>(SelectedServiceQuest, TEXT("Quest UI"), false);
	if (UWidget* Goals = Find(TEXT("QuestGoalsSurface"))) Goals->SetVisibility(Quest ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (!Quest)
	{
		Label(TEXT("QuestTitle"), bFiltered?NSLOCTEXT("PADO.NPC","EmptyQuestCategory","의뢰를 선택하세요"):NSLOCTEXT("PADO.NPC", "QuestEmptyTitle", "현재 진행할 의뢰가 없습니다"));
		if(!bFiltered) Label(TEXT("QuestDialogue"), NSLOCTEXT("PADO.NPC", "NoCurrentQuest", "지금 맡길 일이 없어."));
		Label(TEXT("QuestNotice"), LockedQuestNotice);
		for (const TCHAR* Section : {TEXT("QuestMaterialSection"), TEXT("QuestRewardSection"), TEXT("QuestUnlockSection")})
			if (UWidget* Widget = Find(Section)) Widget->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	const auto& Evaluation=Evaluate(SelectedServiceQuest);
	const bool bCompleted = Evaluation.bCompleted;
	const bool bAccepted = Evaluation.bAccepted;
	bSelectedQuestWasAccepted = bAccepted && !bCompleted;
	Label(TEXT("QuestTitle"), Text(Quest->TitleKey));
	if(Find(TEXT("QuestBriefing")))
	{
		Label(TEXT("QuestBriefing"),PDQuestPresentation::Story(*Quest,bCompleted));
		Label(TEXT("QuestDialogue"), Text(bCompleted ? Quest->CompleteLineKey : Quest->AcceptLineKey));
	}
	else Label(TEXT("QuestDialogue"),PDQuestPresentation::Story(*Quest,bCompleted));
	if(auto* Image=Cast<UImage>(Find(TEXT("QuestArtwork"))))
	{
		if(AuthoredQuestImage.Get()!=Image){AuthoredQuestImage=Image;QuestArtworkFallback=Image->GetBrush();}
		PDQuestPresentation::SetArtwork(*Image,Quest->Artwork.LoadSynchronous(),QuestArtworkFallback);
	}
	if (Quest->bAutoAccept && Quest->Objectives.IsEmpty()) Label(TEXT("QuestAutomatic"), UPDServiceViewModel::Text(TEXT("Quest.BossManaged")));
	else if(Quest->Objectives.ContainsByPredicate([](const auto& G){return G.bSameRaid;}))
		Label(TEXT("QuestAutomatic"),NSLOCTEXT("PADO.Quest","SameRaid","같은 레이드에서 달성"));
	Label(TEXT("QuestPrerequisites"), PrerequisiteText(*Table, *Quest));
	for (int32 Index=0;Index<Quest->Materials.Num();++Index)
	{
		const auto& Item=Quest->Materials[Index];
		const auto* Definition = Catalog ? Catalog->FindDefinition(FGameplayTag::RequestGameplayTag(Item.ItemId, false)) : nullptr;
		const auto* Progress=Evaluation.Goals.FindByPredicate([Index](const auto& Goal){return Goal.bMaterial && Goal.DefinitionIndex==Index;});
		const int32 Owned=Progress?Progress->Current:0;
		const bool bKnown=Progress && Progress->bKnown;
		if (MaterialSlots && Definition)
		{
			const FText CountText = bAccepted || bCompleted
				? FText::Format(NSLOCTEXT("PADO.NPC", "ServiceOwnedRequired", "{0} / {1}"), bKnown?FText::AsNumber(Owned):FText::AsCultureInvariant(TEXT("-")), FText::AsNumber(Item.Count))
				: FText::AsNumber(Item.Count);
			const bool bMissing = bAccepted && bKnown && Progress && !Progress->bMet;
			const FText Status = bMissing ? FText::Format(NSLOCTEXT("PADO.NPC", "ServiceItemShortage", "{0}개 부족"), FText::AsNumber(Item.Count - Owned)) : FText::GetEmpty();
			AddItemSlot(MaterialSlots, Definition, CountText, Status, bMissing);
		}
		else AddText(Materials, FText::Format(NSLOCTEXT("PADO.Quest", "MaterialOwnedProgress", "{0}  {1} / {2}"),
			ItemName(Item.ItemId, Catalog), bKnown?FText::AsNumber(Owned):FText::AsCultureInvariant(TEXT("-")), FText::AsNumber(Item.Count)), false, false,
			bKnown && Progress && !Progress->bMet ? FName(TEXT("RowNegative")) : NAME_None);
	}
	for(const auto& Goal:Evaluation.Goals)
	{
		if(Goal.bMaterial)continue;
		AddText(Materials,FText::Format(NSLOCTEXT("PADO.Quest","ObjectiveProgress","{0}  {1} / {2}"),
			PDQuestPresentation::GoalLabel(Goal,*Quest,Catalog,Service->GetQuestTargets()),FText::AsNumber(Goal.Current),FText::AsNumber(Goal.Required)));
	}
	if(Quest->RewardMoney>0) AddText(Rewards,FText::Format(NSLOCTEXT("PADO.Quest","MoneyReward","◇ {0}"),FText::AsNumber(Quest->RewardMoney)));
	for (const FPDServiceQuestItem& Item : Quest->Rewards)
	{
		const auto* Definition = Catalog ? Catalog->FindDefinition(FGameplayTag::RequestGameplayTag(Item.ItemId, false)) : nullptr;
		if (RewardSlots && Definition) AddItemSlot(RewardSlots, Definition, FText::AsNumber(Item.Count));
		else AddText(Rewards, FText::Format(UPDServiceViewModel::Text(TEXT("Quest.Reward")), ItemName(Item.ItemId, Catalog), FText::AsNumber(Item.Count)));
	}
	for (FName Item : Quest->UnlockItems)
	{
		const auto* Definition = Catalog ? Catalog->FindDefinition(FGameplayTag::RequestGameplayTag(Item, false)) : nullptr;
		if (UnlockSlots && Definition) AddItemSlot(UnlockSlots, Definition, FText::GetEmpty(), NSLOCTEXT("PADO.NPC", "ServiceUnlockPreview", "제작 해금"), false, !bCompleted);
		else AddText(Rewards, FText::Format(UPDServiceViewModel::Text(TEXT("Quest.Unlock")), ItemName(Item, Catalog)));
	}
	for (FName ServiceId : Quest->UnlockServices)
		AddText(Rewards, FText::Format(UPDServiceViewModel::Text(TEXT("Quest.Unlock")), UPDServiceViewModel::Text(*(TEXT("Service.") + ServiceId.ToString()))));
	for (const auto& Section : {TPair<FName, bool>(TEXT("QuestMaterialSection"), ((bFiltered || !bCompleted) && !Quest->Materials.IsEmpty()) || !Quest->Objectives.IsEmpty()),
		TPair<FName, bool>(TEXT("QuestRewardSection"), !Quest->Rewards.IsEmpty() || !Quest->UnlockServices.IsEmpty() || Quest->RewardMoney>0),
		TPair<FName, bool>(TEXT("QuestUnlockSection"), !Quest->UnlockItems.IsEmpty())})
		if (UWidget* Widget = Find(*Section.Key.ToString())) Widget->SetVisibility(Section.Value ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (bStationQuestView && bCompleted)
	{
		Label(TEXT("QuestNotice"), LockedQuestNotice);
		auto NextIds=NPCData->Quests;
		NextIds.RemoveAll([&](FName Id){const auto* Row=Table->FindRow<FPDServiceQuestData>(Id,TEXT("Next quest"),false);return !Row || State.CompletedQuests.Contains(Id) || !Service->HasQuestPrerequisite(*Row) || (Row->bAutoAccept && Row->Objectives.IsEmpty());});
		const auto IsNewFollowUp = [&](FName Id)
		{
			if (State.AcceptedQuests.Contains(Id)) return false;
			const auto* Row = Table->FindRow<FPDServiceQuestData>(Id, TEXT("Quest follow-up"), false);
			return Row && Row->Prerequisites.ContainsByPredicate([&](const FPDServiceQuestPrerequisite& Group)
			{
				return Group.AllOf.ContainsByPredicate([&](const FPDServiceQuestRequirement& Requirement)
				{
					return Requirement.QuestId == SelectedServiceQuest;
				}) && !Group.AllOf.ContainsByPredicate([&](const FPDServiceQuestRequirement& Requirement)
				{
					return !Service->IsQuestRequirementMet(Requirement);
				});
			});
		};
		NextIds.StableSort([&](FName A, FName B)
		{
			const bool bAFollowUp = IsNewFollowUp(A);
			const bool bBFollowUp = IsNewFollowUp(B);
			return bAFollowUp != bBFollowUp ? bAFollowUp : Rank(A) < Rank(B);
		});
		if(bFiltered && !NextIds.IsEmpty()) Label(TEXT("QuestNotice"),FText::GetEmpty());
		if (!NextIds.IsEmpty())
		{
			Action->SetVisibility(ESlateVisibility::Visible);
			Action->SetButtonText(NSLOCTEXT("PADO.NPC", "ViewNextQuest", "다음 의뢰 보기"));
			Action->SetIsEnabled(!Screen().IsBusy());
			BindRowAction(*Action, [this, Next = NextIds[0]] { if (!Screen().IsBusy()) SelectQuest(Next); });
		}
	}
	else if ((!Quest->bAutoAccept || !Quest->Objectives.IsEmpty()) && !bCompleted)
	{
		if (bAccepted) Label(TEXT("QuestNotice"),PDQuestPresentation::SubmissionReason(Evaluation));
		if (Screen().IsBusy()) Label(TEXT("QuestNotice"), UPDServiceViewModel::Text(TEXT("Status.Pending")));
		if (!bAccepted && Screen().IsServiceLocked()) Label(TEXT("QuestNotice"), UPDServiceViewModel::Text(TEXT("Reject.ReadyLocked")));
		Action->SetVisibility(ESlateVisibility::Visible);
		Action->SetButtonText(Text(bAccepted ? TEXT("Quest.Submit") : TEXT("Quest.Accept")));
		Action->SetIsEnabled(!Screen().IsBusy() && (bAccepted ? Evaluation.bCanSubmit : !Screen().IsServiceLocked() && Service->HasQuestPrerequisite(*Quest)));
		Action->SetToolTipText(bAccepted?PDQuestPresentation::SubmissionReason(Evaluation):FText::GetEmpty());
		BindRowAction(*Action, [this] {
			UPDServiceTradeBinding* CurrentBinding = GetServiceBinding();
			if (!CurrentBinding || Screen().IsBusy() || Screen().IsServiceLocked()) return;
			const UPDServiceComponent* Current = CurrentBinding->GetService();
			const bool bAlreadyAccepted = Current && Current->GetRuntimeState().AcceptedQuests.Contains(SelectedServiceQuest);
			const auto Type=bAlreadyAccepted?EPDServiceType::QuestSubmit:EPDServiceType::QuestAccept;
			if(auto* Player=Screen().GetOwningLocalPlayer())if(auto* UI=Player->GetSubsystem<UPDUISubsystem>())
				UI->FindOrCreateViewModel<UPDJournalViewModel>()->ObserveIntent(Type,SelectedServiceQuest);
			CurrentBinding->RequestProgress(Type, SelectedServiceQuest);
		});
	}

}
