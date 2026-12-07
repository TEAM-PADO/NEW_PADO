#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/PDQuestEvaluation.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceProgressData.h"
#include "AI/PDAICharacterBase.h"
#include "Character/PDPlayerController.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Inventory/PDInventoryComponent.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"

namespace
{
	UPDInventoryComponent* QuestBag(const UPDServiceComponent& Service)
	{
		const auto* PC=Cast<APlayerController>(Service.GetOwner());
		return PC && PC->PlayerState ? PC->PlayerState->FindComponentByClass<UPDInventoryComponent>() : nullptr;
	}
}

bool FPDServiceProgressData::ValidateObjectiveState(FString& OutError) const
{
	TSet<FName> Goals;
	for(FName Id:GoalCompletedQuests)
	{
		if(Id.IsNone() || Id.GetStringLength()>128 || Goals.Contains(Id) || (!AcceptedQuests.Contains(Id) && !CompletedQuests.Contains(Id)))
			{OutError=TEXT("Invalid goal-completed quest ID");return false;}
		Goals.Add(Id);
	}
	TSet<FString> Keys;
	for(const auto& P:QuestObjectives)
	{
		const FString Key=P.QuestId.ToString()+TEXT("/")+P.ObjectiveId.ToString();
		if(P.QuestId.IsNone() || P.ObjectiveId.IsNone() || P.QuestId.GetStringLength()>128 || P.ObjectiveId.GetStringLength()>128
			|| P.Count<0 || Keys.Contains(Key) || P.VisitedTargets.Num()>128 || (!AcceptedQuests.Contains(P.QuestId) && !CompletedQuests.Contains(P.QuestId)))
			{OutError=TEXT("Invalid or duplicate quest objective progress");return false;}
		Keys.Add(Key);TSet<FName> Visits;
		for(FName Id:P.VisitedTargets)
		{
			if(Id.IsNone() || Id.GetStringLength()>128 || Visits.Contains(Id)){OutError=TEXT("Invalid distinct visit IDs");return false;}
			Visits.Add(Id);
		}
	}
	Keys.Reset();
	for(const auto& H:QuestHistory)
	{
		const FString Key=FString::FromInt(static_cast<int32>(H.Type))+TEXT("/")+H.TargetId.ToString();
		if(H.TargetId.IsNone() || H.TargetId.GetStringLength()>128 || H.Type>EPDQuestObjectiveType::Interact || H.Count<0 || Keys.Contains(Key))
			{OutError=TEXT("Invalid quest event history");return false;}
		Keys.Add(Key);
	}
	TSet<FGuid> Events;
	if(ProcessedQuestEvents.Num()>128){OutError=TEXT("Quest deduplication cache exceeds limit");return false;}
	for(const FGuid& Id:ProcessedQuestEvents)
	{
		if(!Id.IsValid() || Events.Contains(Id)){OutError=TEXT("Invalid duplicate quest event ID");return false;}
		Events.Add(Id);
	}
	return true;
}

int32 UPDServiceComponent::GetObjectiveCount(FName QuestId,FName ObjectiveId) const
{
	const auto* Progress=RuntimeState.QuestObjectives.FindByPredicate([=](const auto& P){return P.QuestId==QuestId && P.ObjectiveId==ObjectiveId;});
	return Progress ? Progress->Count : 0;
}

bool UPDServiceComponent::IsQuestInProgress(FName QuestId) const
{
	return RuntimeState.AcceptedQuests.Contains(QuestId)
		&& !RuntimeState.GoalCompletedQuests.Contains(QuestId)
		&& !RuntimeState.CompletedQuests.Contains(QuestId);
}

bool UPDServiceComponent::AreQuestGoalsMet(FName QuestId) const
{
	const auto* Table=GetServiceQuests();
	const auto* Quest=Table ? Table->FindRow<FPDServiceQuestData>(QuestId,TEXT("Quest goals"),false) : nullptr;
	const auto Evaluation = PDQuestEvaluation::Evaluate(QuestId, Quest, RuntimeState, QuestBag(*this));
	return Evaluation.bGoalReached || Evaluation.bGoalsMet;
}

void UPDServiceComponent::BindQuestInventory()
{
	auto* Bag=QuestBag(*this);
	if(ObjectiveInventory.Get()==Bag) return;
	if(auto* Previous=ObjectiveInventory.Get()) Previous->OnInventoryChanged.RemoveDynamic(this,&ThisClass::HandleQuestInventoryChanged);
	ObjectiveInventory=Bag;
	if(Bag) Bag->OnInventoryChanged.AddUniqueDynamic(this,&ThisClass::HandleQuestInventoryChanged);
}

void UPDServiceComponent::HandleQuestInventoryChanged()
{
	if(!bExecuting) RefreshQuestGoals();
}

void UPDServiceComponent::RefreshQuestGoals(bool bCommit)
{
	if(!GetOwner() || !GetOwner()->HasAuthority() || !AllowsServiceByPersistence()) return;
	BindQuestInventory();
	const auto RegionsBefore=GetEffectiveUnlockedRegions();
	const auto* Table=GetServiceQuests(); if(!Table) return;
	bool bChanged=false;
	const auto Ids=Table->GetRowNames();
	// A finite prerequisite graph may unlock several automatic followers in one server event.
	for(int32 Pass=0;Pass<=Ids.Num();++Pass)
	{
		bool bPassChanged=false;
		for(FName Id:Ids)
		{
			const auto* Quest=Table->FindRow<FPDServiceQuestData>(Id,TEXT("Quest advancement"),false);
			if(!Quest || RuntimeState.CompletedQuests.Contains(Id)) continue;
			if(Quest->bAutoAccept && !Quest->Objectives.IsEmpty() && !RuntimeState.AcceptedQuests.Contains(Id) && HasQuestPrerequisite(*Quest))
			{
				RuntimeState.AcceptedQuests.Add(Id); bPassChanged=true;
			}
			if(!RuntimeState.AcceptedQuests.Contains(Id)) continue;
			for(const auto& Goal:Quest->Objectives)
			{
				if(!Goal.bAllowPriorCompletion || Goal.bSameRaid || !Goal.RequiresObjectives.IsEmpty() || GetObjectiveCount(Id,Goal.Id)>=Goal.Count) continue;
				int32 Prior=0; TArray<FName> Targets;
				for(const auto& History:RuntimeState.QuestHistory)
					if(History.Type==Goal.Type && Goal.Targets.Contains(History.TargetId))
					{
						Prior=static_cast<int32>(FMath::Min<int64>(Goal.Count,int64(Prior)+History.Count));
						if(History.Count>0) Targets.AddUnique(History.TargetId);
					}
				if(Prior<=GetObjectiveCount(Id,Goal.Id)) continue;
				auto* Progress=RuntimeState.QuestObjectives.FindByPredicate([=](const auto& P){return P.QuestId==Id && P.ObjectiveId==Goal.Id;});
				if(!Progress){Progress=&RuntimeState.QuestObjectives.AddDefaulted_GetRef();Progress->QuestId=Id;Progress->ObjectiveId=Goal.Id;}
				Progress->Count=Prior;Progress->VisitedTargets=MoveTemp(Targets);bPassChanged=true;
			}
			if(!RuntimeState.GoalCompletedQuests.Contains(Id) && AreQuestGoalsMet(Id))
			{
				RuntimeState.GoalCompletedQuests.Add(Id);
				for(FName Region:Quest->GoalUnlockRegions) RuntimeState.UnlockedRegions.AddUnique(Region);
				bPassChanged=true;
			}
		}
		bChanged|=bPassChanged;if(!bPassChanged) break;
	}
	if(bChanged && bCommit){CommitQuestProgress();NotifyRegionUnlocksIfChanged(RegionsBefore);}
}

void UPDServiceComponent::CommitQuestProgress()
{
	if(RuntimeState.Revision==MAX_int64) return;
	++RuntimeState.Revision;
	if(auto* PC=Cast<APDPlayerController>(GetOwner())) PC->NotifyQuestProgressChanged();
	OnRuntimeChanged.Broadcast();
}

void UPDServiceComponent::BeginQuestRaid(const FGuid& RaidId)
{
	if(!GetOwner() || !GetOwner()->HasAuthority() || !AllowsServiceByPersistence() || !RaidId.IsValid() || RuntimeState.QuestRaidId==RaidId) return;
	// An interrupted old raid is a failure, even when its result UI was never reached.
	if(RuntimeState.QuestRaidId.IsValid() && RuntimeState.ResolvedQuestRaidId!=RuntimeState.QuestRaidId)
		ResolveQuestRaid(RuntimeState.QuestRaidId,false,NAME_None);
	const auto PreviousObjectives=RuntimeState.QuestObjectives;
	const auto RegionsBefore=GetEffectiveUnlockedRegions();
	const auto PreviousAccepted=RuntimeState.AcceptedQuests;
	const auto PreviousGoals=RuntimeState.GoalCompletedQuests;
	const auto* Table=GetServiceQuests();
	RuntimeState.QuestObjectives.RemoveAll([&](const auto& P)
	{
		const auto* Q=Table ? Table->FindRow<FPDServiceQuestData>(P.QuestId,TEXT("Quest raid reset"),false) : nullptr;
		const auto* Goal=Q ? Q->Objectives.FindByPredicate([&](const auto& G){return G.Id==P.ObjectiveId;}) : nullptr;
		return Goal && Goal->bSameRaid && !RuntimeState.GoalCompletedQuests.Contains(P.QuestId) && !RuntimeState.CompletedQuests.Contains(P.QuestId);
	});
	RuntimeState.QuestRaidId=RaidId;
	RefreshQuestGoals(false);
	if(RuntimeState.QuestObjectives!=PreviousObjectives || RuntimeState.AcceptedQuests!=PreviousAccepted || RuntimeState.GoalCompletedQuests!=PreviousGoals)
		{CommitQuestProgress();NotifyRegionUnlocksIfChanged(RegionsBefore);}
}

void UPDServiceComponent::RecordQuestEvent(EPDQuestObjectiveType Type,FName TargetId,const FGuid& RaidId,const FGuid& EventId)
{
	if(!GetOwner() || !GetOwner()->HasAuthority() || !AllowsServiceByPersistence() || bExecuting || !RaidId.IsValid()
		|| RaidId!=RuntimeState.QuestRaidId || RuntimeState.ResolvedQuestRaidId==RaidId || !EventId.IsValid()
		|| RuntimeState.ProcessedQuestEvents.Contains(EventId)) return;
	const auto* Targets=GetQuestTargets();
	const auto* Target=Targets ? Targets->FindRow<FPDQuestTargetData>(TargetId,TEXT("Quest event target"),false) : nullptr;
	if(!Target || Target->Type!=Type) return;
	const auto RegionsBefore=GetEffectiveUnlockedRegions();
	if(!Target->RegionId.IsNone())
	{
		const auto* Mode=GetWorld()->GetAuthGameMode<APDRaidGameMode>();
		if(!Mode || Mode->GetQuestRegionId()!=Target->RegionId) return;
	}
	TGuardValue<bool> Guard(bExecuting,true);
	if(RuntimeState.ProcessedQuestEvents.Num()>=128) RuntimeState.ProcessedQuestEvents.RemoveAt(0);
	RuntimeState.ProcessedQuestEvents.Add(EventId);
	auto* History=RuntimeState.QuestHistory.FindByPredicate([=](const auto& H){return H.Type==Type && H.TargetId==TargetId;});
	if(!History){History=&RuntimeState.QuestHistory.AddDefaulted_GetRef();History->Type=Type;History->TargetId=TargetId;}
	History->Count=PDQuestUsesDistinctTargets(Type) ? 1 : static_cast<int32>(FMath::Min<int64>(MAX_int32,int64(History->Count)+1));
	RefreshQuestGoals(false);
	const auto* Table=GetServiceQuests();
	// Snapshot before processing: an event cannot satisfy its own newly unlocked successor.
	const auto Accepted=RuntimeState.AcceptedQuests;
	for(FName Id:Accepted)
	{
		const auto* Quest=Table ? Table->FindRow<FPDServiceQuestData>(Id,TEXT("Quest event"),false) : nullptr;
		if(!Quest || RuntimeState.CompletedQuests.Contains(Id)) continue;
		const auto Before=RuntimeState.QuestObjectives;
		for(const auto& Goal:Quest->Objectives)
		{
			if(Goal.Type!=Type || !Goal.Targets.Contains(TargetId) || Goal.Count<=0) continue;
			if(Goal.RequiresObjectives.ContainsByPredicate([&](FName Required)
			{
				const auto* Definition=Quest->Objectives.FindByPredicate([=](const auto& G){return G.Id==Required;});
				const auto* Previous=Before.FindByPredicate([=](const auto& P){return P.QuestId==Id && P.ObjectiveId==Required;});
				return !Definition || !Previous || Previous->Count<Definition->Count;
			})) continue;
			auto* Progress=RuntimeState.QuestObjectives.FindByPredicate([=](const auto& P){return P.QuestId==Id && P.ObjectiveId==Goal.Id;});
			if(!Progress){Progress=&RuntimeState.QuestObjectives.AddDefaulted_GetRef();Progress->QuestId=Id;Progress->ObjectiveId=Goal.Id;}
			if(PDQuestUsesDistinctTargets(Goal.Type))
			{
				Progress->VisitedTargets.AddUnique(TargetId);Progress->Count=FMath::Min(Goal.Count,Progress->VisitedTargets.Num());
			}
			else Progress->Count=static_cast<int32>(FMath::Min<int64>(Goal.Count,int64(Progress->Count)+1));
			Progress->RaidId=RaidId;
		}
	}
	RefreshQuestGoals(false);CommitQuestProgress();NotifyRegionUnlocksIfChanged(RegionsBefore);
}

void UPDServiceComponent::RecordQuestVisit(FName TargetId,const FGuid& RaidId)
{
	RecordQuestEvent(EPDQuestObjectiveType::Visit,TargetId,RaidId,FGuid::NewGuid());
}

void UPDServiceComponent::RecordQuestInteraction(FName TargetId, const FGuid& RaidId)
{
	RecordQuestEvent(EPDQuestObjectiveType::Interact, TargetId, RaidId, FGuid::NewGuid());
}

void UPDServiceComponent::RecordQuestKill(const AActor& Enemy, const FGuid& RaidId, const FGuid& EventId, const APDRaidGameState* KillerRaid)
{
	static const FName EliteZombie(TEXT("Carcass_EliteZombie"));
	static const FName EliteRaider(TEXT("Carcass_EliteRaider"));
	const UDataTable* Targets = GetQuestTargets();
	if (!Targets || Enemy.GetWorld() != GetWorld()) return;
	const auto* Placed = Cast<APDAICharacterBase>(&Enemy);
	const FName PlacedId = Placed ? Placed->QuestTargetId : NAME_None;
	for (FName Id : Targets->GetRowNames())
	{
		const auto* Target = Targets->FindRow<FPDQuestTargetData>(Id, TEXT("Quest kill target"), false);
		if (!Target || Target->Type != EPDQuestObjectiveType::Kill || Target->ActorClass.IsNull()) continue;
		// 처치마다 대상 BP를 동기 로드하면 1.7~3.5초 멈춘다. 아직 메모리에 없는 클래스는 맵에 살아 있는 적일 수 없어 판정이 같다.
		const UClass* TargetClass = Target->ActorClass.Get();
		if (!TargetClass || !Enemy.IsA(TargetClass) || (Target->bPlacedActorOnly && PlacedId != Id)) continue;

		const FGuid TargetEvent(EventId.A, EventId.B, EventId.C, EventId.D ^ GetTypeHash(Id));
		RecordQuestEvent(EPDQuestObjectiveType::Kill, Id, RaidId, TargetEvent);
		// Named Carcass targets exist once per raid, so the whole unresolved party shares the credit.
		if (!KillerRaid || (Id != EliteZombie && Id != EliteRaider && !Target->bPlacedActorOnly)) continue;
		for (const FPDRaidParticipant& Member : KillerRaid->GetRaidParticipants())
		{
			if (!Member.IsUnresolved() || Member.bLeaving || !IsValid(Member.PlayerState)) continue;
			auto* Teammate = Find(Member.PlayerState);
			if (Teammate && Teammate != this)
				Teammate->RecordQuestEvent(EPDQuestObjectiveType::Kill, Id, RaidId, TargetEvent);
		}
	}
}

void UPDServiceComponent::ResolveQuestRaid(const FGuid& RaidId,bool bExtracted,FName RegionId)
{
	if(!GetOwner() || !GetOwner()->HasAuthority() || !AllowsServiceByPersistence() || !RaidId.IsValid()
		|| RuntimeState.QuestRaidId!=RaidId || RuntimeState.ResolvedQuestRaidId==RaidId) return;
	if(bExtracted)
	{
		const auto* Targets=GetQuestTargets();
		if(Targets) for(FName Id:Targets->GetRowNames())
		{
			const auto* Target=Targets->FindRow<FPDQuestTargetData>(Id,TEXT("Quest extraction target"),false);
			if(Target && Target->Type==EPDQuestObjectiveType::Extract && (Target->RegionId.IsNone() || Target->RegionId==RegionId))
				RecordQuestEvent(EPDQuestObjectiveType::Extract,Id,RaidId,FGuid(RaidId.A,RaidId.B,RaidId.C,RaidId.D^GetTypeHash(Id)));
		}
	}
	else
	{
		const auto* Table=GetServiceQuests();
		RuntimeState.QuestObjectives.RemoveAll([&](const auto& P)
		{
			const auto* Q=Table ? Table->FindRow<FPDServiceQuestData>(P.QuestId,TEXT("Quest failure"),false) : nullptr;
			const auto* G=Q ? Q->Objectives.FindByPredicate([&](const auto& O){return O.Id==P.ObjectiveId;}) : nullptr;
			if(!G || G->bPersistOnFailure || RuntimeState.CompletedQuests.Contains(P.QuestId)) return false;
			RuntimeState.GoalCompletedQuests.Remove(P.QuestId);return true;
		});
	}
	RuntimeState.ResolvedQuestRaidId=RaidId;
	const auto RegionsBefore=GetEffectiveUnlockedRegions();
	RefreshQuestGoals(false);CommitQuestProgress();NotifyRegionUnlocksIfChanged(RegionsBefore);
}
