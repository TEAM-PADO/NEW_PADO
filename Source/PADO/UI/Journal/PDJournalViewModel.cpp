#include "UI/Journal/PDJournalViewModel.h"
#include "UI/Journal/PDQuestPresentation.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Struct/PDNPCData.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

namespace
{
	FText JournalItemName(FName Id,const UPDItemCatalog* Catalog)
	{
		const auto Tag=FGameplayTag::RequestGameplayTag(Id,false);
		const auto* Definition=Catalog && Tag.IsValid()?Catalog->FindDefinition(Tag):nullptr;
		return Definition?Definition->DisplayName:UPDServiceViewModel::Text(*(TEXT("Item.")+Id.ToString()));
	}
}

bool UPDJournalViewModel::MakeEntry(FName Id,const UDataTable* Table,const UPDItemCatalog* Catalog,bool bCompleted,FPDJournalEntry& Out)
{
	const auto* Quest=Table?Table->FindRow<FPDServiceQuestData>(Id,TEXT("Journal"),false):nullptr;
	if (!Quest) return false;
	Out=FPDJournalEntry();Out.Id=Id;Out.NpcId=Quest->NpcId;Out.bCompleted=bCompleted;
	Out.Title=UPDServiceViewModel::Text(*Quest->TitleKey.ToString());
	Out.Story=PDQuestPresentation::Story(*Quest,bCompleted);
	Out.Artwork=Quest->Artwork;Out.RegionId=Quest->RegionId;Out.RewardMoney=Quest->RewardMoney;
	if (const auto* NPCs=LoadObject<UDataTable>(nullptr,TEXT("/Game/PADO/NPC/DT_NPCs.DT_NPCs")))
		if (const auto* NPC=NPCs->FindRow<FPDNPCData>(Quest->NpcId,TEXT("Journal giver"),false)) Out.Giver=NPC->DisplayName;
	for (const auto& Item:Quest->Materials)
	{
		Out.Objectives.Add(FText::Format(NSLOCTEXT("PADO.Journal","MaterialGoal","{0} {1}개 전달"),JournalItemName(Item.ItemId,Catalog),Item.Count));
		Out.RequiredCounts.Add(Item.Count);
	}
	const auto* Targets=LoadObject<UDataTable>(nullptr,TEXT("/Game/PADO/NPC/DT_QuestTargets.DT_QuestTargets"));
	for(const auto& Goal:Quest->Objectives){Out.Objectives.Add(PDQuestPresentation::Objective(Goal,Targets));Out.RequiredCounts.Add(Goal.Count);}
	if (Out.Objectives.IsEmpty()) Out.Objectives.Add(UPDServiceViewModel::Text(*Quest->AcceptLineKey.ToString()));
	Out.Rewards=Quest->Rewards;Out.UnlockItems=Quest->UnlockItems;Out.Materials=Quest->Materials;
	if (bCompleted)
	{
		FPDServiceRuntimeState Completed; Completed.CompletedQuests.Add(Id);
		Out.Evaluation=PDQuestEvaluation::Evaluate(Id,Quest,Completed,nullptr);
		for(const auto& Goal:Out.Evaluation.Goals)Out.Counts.Add(Goal.Current);
		Out.bGoalsMet=Out.Evaluation.bGoalsMet;
	}
	return true;
}

TArray<FPDJournalEntry> UPDJournalViewModel::BuildCompleted(const FPDServiceRuntimeState& State,const UDataTable* Table,const UPDItemCatalog* Catalog)
{
	TArray<FPDJournalEntry> Entries;TArray<FName> Ids=State.CompletedQuests;Ids.Sort(FNameLexicalLess());FName Previous;
	for (const FName Id:Ids)
	{
		if (Id.IsNone() || Id==Previous) continue;Previous=Id;
		FPDJournalEntry Entry;if (MakeEntry(Id,Table,Catalog,true,Entry)) Entries.Add(MoveTemp(Entry));
	}
	return Entries;
}

void UPDJournalViewModel::OnViewModelInitialized()
{
	if (auto* Player=GetOwningLocalPlayer())
	{
		Requests=Player->GetSubsystem<UPDServiceRequestSubsystem>();
		if (auto* Source=Requests.Get()) Source->OnServiceRequestComplete.AddUniqueDynamic(this,&ThisClass::RequestCompleted);
	}
	BindSources();Refresh();
}
void UPDJournalViewModel::OnViewModelDeinitialized()
{
	UnbindSources();if (auto* Source=Requests.Get()) Source->OnServiceRequestComplete.RemoveDynamic(this,&ThisClass::RequestCompleted);Requests.Reset();
}
void UPDJournalViewModel::OnPlayerControllerChanged(APlayerController* Controller)
{
	if (BoundController.Get()!=Controller) {DeliveredRequests.Reset();IntentQuest=NAME_None;bAwaitingResult=false;ShortcutUntil=0;}
	BoundController=Controller;UnbindSources();BindSources();Refresh();
}
void UPDJournalViewModel::OnWorldChanged() {IntentQuest=NAME_None;bAwaitingResult=false;ShortcutUntil=0;UnbindSources();BindSources();Refresh();}
void UPDJournalViewModel::UnbindSources()
{
	if (auto* Source=Service.Get()) Source->OnRuntimeChanged.Remove(RuntimeHandle);
	if (auto* Bag=Inventory.Get()) Bag->OnInventoryChanged.RemoveDynamic(this,&ThisClass::InventoryChanged);
	Service.Reset();Inventory.Reset();RuntimeHandle.Reset();GoalCounts.Reset();JournalRevision=INDEX_NONE;BagRevision=INDEX_NONE;
}
void UPDJournalViewModel::BindSources()
{
	auto* PC=GetOwningPlayerController();
	auto* Source=PC?PC->FindComponentByClass<UPDServiceComponent>():nullptr;
	auto* Bag=PC && PC->PlayerState?PC->PlayerState->FindComponentByClass<UPDInventoryComponent>():nullptr;
	if (Source!=Service.Get())
	{
		if (auto* Old=Service.Get()) Old->OnRuntimeChanged.Remove(RuntimeHandle);
		Service=Source;JournalRevision=INDEX_NONE;GoalCounts.Reset();
		RuntimeHandle=Source?Source->OnRuntimeChanged.AddUObject(this,&ThisClass::Refresh):FDelegateHandle();
	}
	if (Bag!=Inventory.Get())
	{
		if (auto* Old=Inventory.Get()) Old->OnInventoryChanged.RemoveDynamic(this,&ThisClass::InventoryChanged);
		Inventory=Bag;GoalCounts.Reset();if (Bag) Bag->OnInventoryChanged.AddUniqueDynamic(this,&ThisClass::InventoryChanged);
	}
}
void UPDJournalViewModel::InventoryChanged() {Refresh();}
bool UPDJournalViewModel::GetEntry(FName Id,FPDJournalEntry& Out) const
{
	const auto* Source=Service.Get();const auto* Bag=Inventory.Get();
	if (!Source || !MakeEntry(Id,Source->GetServiceQuests(),Bag?Bag->GetCatalog():nullptr,Source->GetRuntimeState().CompletedQuests.Contains(Id),Out)) return false;
	Out.Evaluation=Source->EvaluateQuest(Id);
	Out.Counts.Reset();
	for(const auto& Goal:Out.Evaluation.Goals)Out.Counts.Add(Goal.Current);
	Out.bGoalsMet=Out.Evaluation.bGoalsMet;
	return true;
}
TArray<FPDJournalEntry> UPDJournalViewModel::GetActiveEntries() const
{
	TArray<FPDJournalEntry> Entries;const auto* Source=Service.Get();if (!Source) return Entries;
	TArray<FName> Ids=Source->GetRuntimeState().AcceptedQuests;Ids.Sort(FNameLexicalLess());FName Previous;
	for (FName Id:Ids) {if (Id==Previous || Source->GetRuntimeState().CompletedQuests.Contains(Id)) continue;Previous=Id;FPDJournalEntry Entry;if(GetEntry(Id,Entry)) Entries.Add(MoveTemp(Entry));}
	return Entries;
}
FName UPDJournalViewModel::GetShortcutQuest() const {return FPlatformTime::Seconds()<ShortcutUntil?ShortcutQuest:NAME_None;}
void UPDJournalViewModel::ObserveIntent(EPDServiceType Type,FName QuestId)
{
	if (Type!=EPDServiceType::QuestAccept && Type!=EPDServiceType::QuestSubmit) return;
	IntentType=Type;IntentQuest=QuestId;bAwaitingResult=false;
}
void UPDJournalViewModel::RequestCompleted(const FPDServiceResult& Result)
{
	if (IntentQuest.IsNone() || Result.Service!=IntentType || Result.RequestId<=0 || DeliveredRequests.Contains(Result.RequestId)) return;
	if (!Result.IsSuccess()) {if (Result.Code!=EPDServiceResultCode::TimedOut) IntentQuest=NAME_None;return;}
	AwaitingResult=Result;bAwaitingResult=true;Refresh();
}
void UPDJournalViewModel::DeliverResult()
{
	const auto* Source=Service.Get();const auto* Bag=Inventory.Get();
	if (!bAwaitingResult || !Source || Source->GetRuntimeState().Revision<AwaitingResult.NewRevision
		|| (AwaitingResult.InventoryRevision>0 && (!Bag || Bag->GetRevision()<AwaitingResult.InventoryRevision))) return;
	const bool bComplete=IntentType==EPDServiceType::QuestSubmit;
	const auto& State=Source->GetRuntimeState();
	if (bComplete?!State.CompletedQuests.Contains(IntentQuest):!State.AcceptedQuests.Contains(IntentQuest)) return;
	FPDQuestFeedback Feedback;Feedback.Kind=bComplete?EPDQuestFeedbackKind::Completed:EPDQuestFeedbackKind::Accepted;
	if (!GetEntry(IntentQuest,Feedback.Entry)) return;
	DeliveredRequests.Add(AwaitingResult.RequestId);bAwaitingResult=false;IntentQuest=NAME_None;
	if (!bComplete) {ShortcutQuest=Feedback.Entry.Id;ShortcutUntil=FPlatformTime::Seconds()+4.5;}
	OnFeedback.Broadcast(Feedback);
}
void UPDJournalViewModel::Refresh()
{
	BindSources();const auto* Source=Service.Get();const auto* Bag=Inventory.Get();
	if (!Source) {if (!CompletedEntries.IsEmpty()) {CompletedEntries.Reset();OnJournalChanged.Broadcast();}return;}
	const auto& State=Source->GetRuntimeState();const auto* Table=Source->GetServiceQuests();
	const int32 CurrentBagRevision=Bag?Bag->GetRevision():INDEX_NONE;
	const int32 RestoreRevision=Bag?Bag->GetProfileRestoreRevision():INDEX_NONE;
	if (ProfileRestoreRevision!=RestoreRevision) {GoalCounts.Reset();ProfileRestoreRevision=RestoreRevision;}
	if (JournalRevision!=State.Revision || BagRevision!=CurrentBagRevision)
	{
		CompletedEntries=BuildCompleted(State,Table,Bag?Bag->GetCatalog():nullptr);JournalRevision=State.Revision;BagRevision=CurrentBagRevision;OnJournalChanged.Broadcast();
	}
	TMap<FName,int32> Current;
	if (Table) for (FName Id:State.AcceptedQuests)
	{
		if (State.CompletedQuests.Contains(Id)) continue;
		const auto* Quest=Table->FindRow<FPDServiceQuestData>(Id,TEXT("Quest progress toast"),false);if (!Quest) continue;
		const auto Evaluation=Source->EvaluateQuest(Id);
		for (const auto& Goal:Evaluation.Goals)
		{
			if (!Goal.bKnown || Goal.Required<=0) continue;
			const int32 Count=Goal.DisplayCount();
			const FName Key(*(Id.ToString()+(Goal.bMaterial?TEXT("/M/"):TEXT("/E/"))+Goal.Id.ToString()));
			if(Current.Contains(Key))continue;
			Current.Add(Key,Count);
			if (const auto* Before=GoalCounts.Find(Key);Before && Count>*Before)
			{
				FPDQuestFeedback Feedback;Feedback.Kind=EPDQuestFeedbackKind::Progress;GetEntry(Id,Feedback.Entry);
				Feedback.ObjectiveItem=Goal.Id;Feedback.Required=Goal.Required;Feedback.Count=Goal.Current;Feedback.bMaterialObjective=Goal.bMaterial;
				Feedback.Entry.Evaluation=Evaluation;
				const FText Label=PDQuestPresentation::GoalLabel(Goal,*Quest,Bag?Bag->GetCatalog():nullptr,Source->GetQuestTargets());
				Feedback.Objective=Goal.bMaterial ? FText::Format(NSLOCTEXT("PADO.Journal","CollectGoal","{0} {1}개 획득하기"),Label,Goal.Required) : Label;
				OnFeedback.Broadcast(Feedback);
			}
		}
	}
	GoalCounts=MoveTemp(Current);DeliverResult();
}
