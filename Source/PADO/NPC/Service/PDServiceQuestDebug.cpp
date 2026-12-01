// Copyright PADO. All Rights Reserved.
#include "NPC/Service/PDServiceComponent.h"

#if !UE_BUILD_SHIPPING

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/PDInventoryComponent.h"
#include "NPC/Service/PDQuestEvaluation.h"
#include "NPC/Service/Struct/PDQuestObjective.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "PADO.h"

/**
 * 테스트 때마다 세이브를 바꾸지 않고 의뢰 진행을 원하는 지점으로 옮기는 개발 명령입니다(출시 빌드 제외).
 * 바뀐 상태는 실제 진행과 같은 CommitQuestProgress 경로로 넘기므로, 프로필이 연결돼 있으면 현재 슬롯에 저장됩니다.
 */
namespace PDServiceQuestDebug
{
	using EState = UPDServiceComponent::EDebugQuestState;

	const TCHAR* StateName(EState State)
	{
		switch (State)
		{
		case EState::Accepted: return TEXT("Accepted");
		case EState::GoalCompleted: return TEXT("Goal");
		default: return TEXT("Completed");
		}
	}

	bool ParseState(const FString& Text, EState& OutState)
	{
		if (Text.Equals(TEXT("Accept"), ESearchCase::IgnoreCase) || Text.Equals(TEXT("Accepted"), ESearchCase::IgnoreCase)) { OutState = EState::Accepted; return true; }
		if (Text.Equals(TEXT("Goal"), ESearchCase::IgnoreCase) || Text.Equals(TEXT("GoalCompleted"), ESearchCase::IgnoreCase)) { OutState = EState::GoalCompleted; return true; }
		if (Text.Equals(TEXT("Complete"), ESearchCase::IgnoreCase) || Text.Equals(TEXT("Completed"), ESearchCase::IgnoreCase)) { OutState = EState::Completed; return true; }
		return false;
	}

	UPDInventoryComponent* FindInventory(const UPDServiceComponent& Service)
	{
		const APlayerController* Controller = Cast<APlayerController>(Service.GetOwner());
		return Controller && Controller->PlayerState ? Controller->PlayerState->FindComponentByClass<UPDInventoryComponent>() : nullptr;
	}

	FString DescribePrerequisites(const FPDServiceQuestData& Quest)
	{
		TArray<FString> Groups;
		for (const FPDServiceQuestPrerequisite& Group : Quest.Prerequisites)
		{
			TArray<FString> Parts;
			for (const FPDServiceQuestRequirement& Requirement : Group.AllOf)
			{
				Parts.Add(Requirement.State == EPDServiceQuestState::Completed ? Requirement.QuestId.ToString()
					: FString::Printf(TEXT("%s(%s)"), *Requirement.QuestId.ToString(),
						Requirement.State == EPDServiceQuestState::Accepted ? TEXT("A") : TEXT("Goal")));
			}
			Groups.Add(FString::Join(Parts, TEXT("&")));
		}
		return Groups.IsEmpty() ? FString(TEXT("-")) : FString::Join(Groups, TEXT(" | "));
	}
}

bool UPDServiceComponent::CanApplyDebugQuestChange(FString& OutMessage) const
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { OutMessage = TEXT("호스트(서버) 플레이어에서만 사용할 수 있습니다."); return false; }
	if (bExecuting) { OutMessage = TEXT("다른 서비스 요청을 처리하는 중입니다."); return false; }
	if (!AllowsServiceByPersistence()) { OutMessage = TEXT("프로필 진행 복원이 끝나지 않았습니다."); return false; }
	if (RuntimeState.Revision == MAX_int64) { OutMessage = TEXT("진행 revision이 한계에 도달했습니다."); return false; }
	if (!GetServiceQuests()) { OutMessage = TEXT("의뢰 표(DT_ServiceQuests)를 불러오지 못했습니다."); return false; }
	return true;
}

void UPDServiceComponent::FinishDebugQuestChange(const TArray<FName>& RegionsBefore, FString& OutMessage)
{
	RefreshQuestGoals(false);
	CommitQuestProgress();
	NotifyRegionUnlocksIfChanged(RegionsBefore);
	OutMessage += bPersistenceBound && bProgressRestored ? TEXT(" [현재 슬롯에 저장 예약]") : TEXT(" [프로필 미연결: 세션에서만 유지]");
}

bool UPDServiceComponent::ApplyDebugQuestState(FName QuestId, EDebugQuestState State, bool bGrantAcceptItems, bool bGrantRewards,
	TArray<FPDServiceQuestItem>& OutGrants, int64& OutMoney, FString& OutMessage)
{
	const FPDServiceQuestData* Quest = GetServiceQuests()->FindRow<FPDServiceQuestData>(QuestId, TEXT("Debug quest"), false);
	if (!Quest) { OutMessage = FString::Printf(TEXT("의뢰 '%s'가 표에 없습니다."), *QuestId.ToString()); return false; }

	const bool bWasAccepted = RuntimeState.AcceptedQuests.Contains(QuestId);
	const bool bWasCompleted = RuntimeState.CompletedQuests.Contains(QuestId);
	if (State == EDebugQuestState::Completed)
	{
		RuntimeState.AcceptedQuests.Remove(QuestId);
		RuntimeState.CompletedQuests.AddUnique(QuestId);
		RuntimeState.GoalCompletedQuests.AddUnique(QuestId);
		for (FName Item : Quest->UnlockItems)
		{
			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Item, false);
			if (Tag.IsValid()) RuntimeState.UnlockedItems.AddTag(Tag);
		}
		for (FName Id : Quest->UnlockServices) RuntimeState.UnlockedServices.AddUnique(Id);
		for (FName Id : Quest->UnlockRegions) RuntimeState.UnlockedRegions.AddUnique(Id);
		for (FName Id : Quest->GoalUnlockRegions) RuntimeState.UnlockedRegions.AddUnique(Id);
		if (bGrantRewards && !bWasCompleted)
		{
			OutMoney += Quest->RewardMoney;
			OutGrants.Append(Quest->Rewards);
		}
		return true;
	}

	// 완료된 의뢰를 다시 진행 상태로 돌릴 때 이미 받은 해금은 남깁니다(필요하면 RecalcUnlocks).
	RuntimeState.CompletedQuests.Remove(QuestId);
	RuntimeState.AcceptedQuests.AddUnique(QuestId);
	if (bGrantAcceptItems && !bWasAccepted && !bWasCompleted && !Quest->bAutoAccept) OutGrants.Append(Quest->AcceptItems);
	if (State == EDebugQuestState::Accepted)
	{
		RuntimeState.GoalCompletedQuests.Remove(QuestId);
		RuntimeState.QuestObjectives.RemoveAll([QuestId](const FPDQuestObjectiveProgress& P) { return P.QuestId == QuestId; });
		return true;
	}

	// 목표 달성: 목표 수치를 채우고 달성 기록과 목표 달성 해금 지역을 남깁니다. 제출 재료는 직접 준비해야 합니다.
	for (const FPDQuestObjective& Goal : Quest->Objectives)
	{
		FPDQuestObjectiveProgress* Progress = RuntimeState.QuestObjectives.FindByPredicate([&](const FPDQuestObjectiveProgress& P)
		{
			return P.QuestId == QuestId && P.ObjectiveId == Goal.Id;
		});
		if (!Progress)
		{
			Progress = &RuntimeState.QuestObjectives.AddDefaulted_GetRef();
			Progress->QuestId = QuestId;
			Progress->ObjectiveId = Goal.Id;
		}
		if (PDQuestUsesDistinctTargets(Goal.Type))
		{
			Progress->VisitedTargets.Reset();
			for (int32 Index = 0; Index < Goal.Targets.Num() && Progress->VisitedTargets.Num() < Goal.Count; ++Index)
				Progress->VisitedTargets.AddUnique(Goal.Targets[Index]);
			Progress->Count = FMath::Min(Goal.Count, Progress->VisitedTargets.Num());
		}
		else Progress->Count = Goal.Count;
	}
	RuntimeState.GoalCompletedQuests.AddUnique(QuestId);
	for (FName Id : Quest->GoalUnlockRegions) RuntimeState.UnlockedRegions.AddUnique(Id);
	return true;
}

bool UPDServiceComponent::CollectDebugJumpChain(FName QuestId, TArray<TPair<FName, EDebugQuestState>>& InOutSteps,
	TSet<FName>& Visiting, FString& OutMessage) const
{
	const FPDServiceQuestData* Quest = GetServiceQuests()->FindRow<FPDServiceQuestData>(QuestId, TEXT("Debug quest chain"), false);
	if (!Quest) { OutMessage = FString::Printf(TEXT("선행 의뢰 '%s'가 표에 없습니다."), *QuestId.ToString()); return false; }
	if (Visiting.Contains(QuestId)) { OutMessage = FString::Printf(TEXT("선행 조건이 '%s'에서 순환합니다."), *QuestId.ToString()); return false; }
	if (Quest->Prerequisites.IsEmpty() || HasQuestPrerequisite(*Quest)) return true;
	Visiting.Add(QuestId);
	// 첫 번째로 비어 있지 않은 OR 조합을 따라갑니다.
	const FPDServiceQuestPrerequisite* Group = Quest->Prerequisites.FindByPredicate([](const FPDServiceQuestPrerequisite& G) { return !G.AllOf.IsEmpty(); });
	if (Group)
	{
		for (const FPDServiceQuestRequirement& Requirement : Group->AllOf)
		{
			if (IsQuestRequirementMet(Requirement)) continue;
			if (!CollectDebugJumpChain(Requirement.QuestId, InOutSteps, Visiting, OutMessage)) return false;
			// 선행 의뢰는 조건 종류와 관계없이 완료로 둡니다(Accepted/Goal 조건도 완료로 충족됩니다).
			if (!InOutSteps.ContainsByPredicate([&](const TPair<FName, EDebugQuestState>& Step) { return Step.Key == Requirement.QuestId; }))
				InOutSteps.Emplace(Requirement.QuestId, EDebugQuestState::Completed);
		}
	}
	Visiting.Remove(QuestId);
	return true;
}

bool UPDServiceComponent::DebugSetQuestState(FName QuestId, EDebugQuestState State, bool bGrantRewards, FString& OutMessage)
{
	TArray<FPDServiceQuestItem> Grants;
	int64 Money = 0;
	if (!CanApplyDebugQuestChange(OutMessage)) return false;
	const TArray<FName> RegionsBefore = GetEffectiveUnlockedRegions();
	const FPDServiceRuntimeState Backup = RuntimeState;
	if (!ApplyDebugQuestState(QuestId, State, true, bGrantRewards, Grants, Money, OutMessage)) { RuntimeState = Backup; return false; }
	if (Money > 0) RuntimeState.Money = RuntimeState.Money > MAX_int64 - Money ? MAX_int64 : RuntimeState.Money + Money;

	if (!Grants.IsEmpty())
	{
		UPDInventoryComponent* Inventory = PDServiceQuestDebug::FindInventory(*this);
		const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
		FPDInventoryServiceTransaction Transaction;
		Transaction.ExpectedRevision = Inventory ? Inventory->GetRevision() : INDEX_NONE;
		Transaction.bGrantToStash = true;
		bool bStash = false;
		if (!Catalog || !PDQuestEvaluation::AppendItemGrants(*Catalog, Grants, Transaction)
			|| Inventory->ServerApplyServiceTransaction(Transaction, bStash) != EPDItemContainerResult::Success)
		{
			RuntimeState = Backup;
			OutMessage = FString::Printf(TEXT("'%s' 아이템 지급에 실패해 변경하지 않았습니다(보관함 공간·아이템 정의 확인)."), *QuestId.ToString());
			return false;
		}
	}
	OutMessage = FString::Printf(TEXT("%s -> %s%s%s"), *QuestId.ToString(), PDServiceQuestDebug::StateName(State),
		Grants.IsEmpty() ? TEXT("") : TEXT(", 아이템 보관함 지급"), Money > 0 ? *FString::Printf(TEXT(", +%lld"), Money) : TEXT(""));
	FinishDebugQuestChange(RegionsBefore, OutMessage);
	return true;
}

bool UPDServiceComponent::DebugJumpToQuest(FName QuestId, EDebugQuestState State, FString& OutMessage)
{
	if (!CanApplyDebugQuestChange(OutMessage)) return false;
	TArray<TPair<FName, EDebugQuestState>> Steps;
	TSet<FName> Visiting;
	if (!CollectDebugJumpChain(QuestId, Steps, Visiting, OutMessage)) return false;

	const TArray<FName> RegionsBefore = GetEffectiveUnlockedRegions();
	const FPDServiceRuntimeState Backup = RuntimeState;
	TArray<FPDServiceQuestItem> SkippedGrants;
	int64 SkippedMoney = 0;
	TArray<FString> Done;
	for (const TPair<FName, EDebugQuestState>& Step : Steps)
	{
		if (!ApplyDebugQuestState(Step.Key, Step.Value, false, false, SkippedGrants, SkippedMoney, OutMessage)) { RuntimeState = Backup; return false; }
		Done.Add(Step.Key.ToString());
	}
	// 대상 의뢰는 일반 명령과 같은 규칙(수락 아이템 지급)으로 처리합니다. 실패하면 선행 처리도 되돌립니다.
	FString TargetMessage;
	if (!DebugSetQuestState(QuestId, State, false, TargetMessage))
	{
		RuntimeState = Backup;
		OutMessage = TargetMessage;
		return false;
	}
	// 선행 완료로 열린 지역까지 포함해 한 번 더 비교합니다(같으면 알림 없음).
	NotifyRegionUnlocksIfChanged(RegionsBefore);
	OutMessage = FString::Printf(TEXT("선행 완료 %d개(%s), %s"), Done.Num(), Done.IsEmpty() ? TEXT("없음") : *FString::Join(Done, TEXT(", ")), *TargetMessage);
	return true;
}

bool UPDServiceComponent::DebugResetQuest(FName QuestId, FString& OutMessage)
{
	if (!CanApplyDebugQuestChange(OutMessage)) return false;
	const TArray<FName> RegionsBefore = GetEffectiveUnlockedRegions();
	if (QuestId.IsNone())
	{
		RuntimeState.AcceptedQuests.Reset();
		RuntimeState.CompletedQuests.Reset();
		RuntimeState.GoalCompletedQuests.Reset();
		RuntimeState.QuestObjectives.Reset();
		RuntimeState.QuestHistory.Reset();
		FString Recalc;
		DebugRecalcQuestUnlocks(Recalc);
		OutMessage = FString::Printf(TEXT("전체 의뢰 초기화. %s"), *Recalc);
		return true;
	}
	if (!GetServiceQuests()->FindRow<FPDServiceQuestData>(QuestId, TEXT("Debug quest reset"), false))
	{
		OutMessage = FString::Printf(TEXT("의뢰 '%s'가 표에 없습니다."), *QuestId.ToString());
		return false;
	}
	RuntimeState.AcceptedQuests.Remove(QuestId);
	RuntimeState.CompletedQuests.Remove(QuestId);
	RuntimeState.GoalCompletedQuests.Remove(QuestId);
	RuntimeState.QuestObjectives.RemoveAll([QuestId](const FPDQuestObjectiveProgress& P) { return P.QuestId == QuestId; });
	OutMessage = FString::Printf(TEXT("%s 초기화(해금은 유지, 필요하면 PD.Quest.RecalcUnlocks)."), *QuestId.ToString());
	FinishDebugQuestChange(RegionsBefore, OutMessage);
	return true;
}

bool UPDServiceComponent::DebugRecalcQuestUnlocks(FString& OutMessage)
{
	if (!CanApplyDebugQuestChange(OutMessage)) return false;
	const TArray<FName> RegionsBefore = GetEffectiveUnlockedRegions();
	const UDataTable* Quests = GetServiceQuests();
	TSet<FGameplayTag> QuestItems, GrantedItems;
	TSet<FName> QuestServices, GrantedServices, QuestRegions, GrantedRegions;
	Quests->ForeachRow<FPDServiceQuestData>(TEXT("Debug unlock recalc"), [&](const FName& Id, const FPDServiceQuestData& Quest)
	{
		const bool bCompleted = RuntimeState.CompletedQuests.Contains(Id);
		const bool bGoal = bCompleted || RuntimeState.GoalCompletedQuests.Contains(Id);
		for (FName Item : Quest.UnlockItems)
		{
			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Item, false);
			if (!Tag.IsValid()) continue;
			QuestItems.Add(Tag);
			if (bCompleted) GrantedItems.Add(Tag);
		}
		for (FName Id2 : Quest.UnlockServices) { QuestServices.Add(Id2); if (bCompleted) GrantedServices.Add(Id2); }
		for (FName Id2 : Quest.UnlockRegions) { QuestRegions.Add(Id2); if (bCompleted) GrantedRegions.Add(Id2); }
		for (FName Id2 : Quest.GoalUnlockRegions) { QuestRegions.Add(Id2); if (bGoal) GrantedRegions.Add(Id2); }
	});

	int32 Added = 0, Removed = 0;
	FGameplayTagContainer Items;
	for (const FGameplayTag& Tag : RuntimeState.UnlockedItems)
	{
		if (QuestItems.Contains(Tag) && !GrantedItems.Contains(Tag)) { ++Removed; continue; }
		Items.AddTag(Tag);
	}
	for (const FGameplayTag& Tag : GrantedItems) if (!Items.HasTagExact(Tag)) { Items.AddTag(Tag); ++Added; }
	RuntimeState.UnlockedItems = MoveTemp(Items);
	const auto Sync = [&](TArray<FName>& Names, const TSet<FName>& Owned, const TSet<FName>& Granted)
	{
		Removed += Names.RemoveAll([&](FName Id) { return Owned.Contains(Id) && !Granted.Contains(Id); });
		for (FName Id : Granted) if (!Names.Contains(Id)) { Names.Add(Id); ++Added; }
	};
	Sync(RuntimeState.UnlockedServices, QuestServices, GrantedServices);
	Sync(RuntimeState.UnlockedRegions, QuestRegions, GrantedRegions);
	OutMessage = FString::Printf(TEXT("해금 재계산: 추가 %d, 제거 %d (의뢰와 무관한 해금은 유지)."), Added, Removed);
	FinishDebugQuestChange(RegionsBefore, OutMessage);
	return true;
}

void UPDServiceComponent::DebugDescribeQuests(const FString& Filter, TArray<FString>& OutLines) const
{
	const UDataTable* Quests = GetServiceQuests();
	if (!Quests) { OutLines.Add(TEXT("의뢰 표를 불러오지 못했습니다.")); return; }
	struct FRow { int32 Order; FString Line; };
	TArray<FRow> Rows;
	Quests->ForeachRow<FPDServiceQuestData>(TEXT("Debug quest list"), [&](const FName& Id, const FPDServiceQuestData& Quest)
	{
		if (!Filter.IsEmpty() && !Id.ToString().Contains(Filter) && !Quest.NpcId.ToString().Contains(Filter)) return;
		const TCHAR* State = RuntimeState.CompletedQuests.Contains(Id) ? TEXT("완료")
			: RuntimeState.GoalCompletedQuests.Contains(Id) ? TEXT("목표달성")
			: RuntimeState.AcceptedQuests.Contains(Id) ? TEXT("진행")
			: HasQuestPrerequisite(Quest) ? TEXT("수락가능") : TEXT("잠김");
		Rows.Add({Quest.DisplayOrder, FString::Printf(TEXT("%-8s %-30s %-20s%s 선행=[%s]"), State, *Id.ToString(), *Quest.NpcId.ToString(),
			Quest.bAutoAccept ? TEXT(" auto") : TEXT(""), *PDServiceQuestDebug::DescribePrerequisites(Quest))});
	});
	Rows.StableSort([](const FRow& A, const FRow& B) { return A.Order < B.Order; });
	for (const FRow& Row : Rows) OutLines.Add(Row.Line);
	OutLines.Add(FString::Printf(TEXT("수락 %d / 완료 %d / 목표달성 %d / 해금 아이템 %d, 서비스 %d, 지역 %d"),
		RuntimeState.AcceptedQuests.Num(), RuntimeState.CompletedQuests.Num(), RuntimeState.GoalCompletedQuests.Num(),
		RuntimeState.UnlockedItems.Num(), RuntimeState.UnlockedServices.Num(), RuntimeState.UnlockedRegions.Num()));
}

namespace PDServiceQuestDebug
{
	UPDServiceComponent* FindHostService(UWorld* World)
	{
		APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		UPDServiceComponent* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
		if (!Service) UE_LOG(LogPDSession, Warning, TEXT("PD.Quest: 로컬 플레이어의 NPC 서비스 컴포넌트를 찾지 못했습니다."));
		return Service;
	}

	void Report(const TCHAR* Command, bool bOk, const FString& Message)
	{
		if (bOk) { UE_LOG(LogPDSession, Display, TEXT("%s: %s"), Command, *Message); }
		else { UE_LOG(LogPDSession, Warning, TEXT("%s 실패: %s"), Command, *Message); }
	}

	void SetState(const TArray<FString>& Args, UWorld* World, EState State, const TCHAR* Command)
	{
		const bool bRewards = Args.IsValidIndex(1) && Args[1].Equals(TEXT("Rewards"), ESearchCase::IgnoreCase);
		if (Args.IsEmpty() || Args.Num() > 2 || (Args.Num() == 2 && (!bRewards || State != EState::Completed)))
		{
			UE_LOG(LogPDSession, Display, TEXT("Usage: %s <QuestId>%s"), Command, State == EState::Completed ? TEXT(" [Rewards]") : TEXT(""));
			return;
		}
		UPDServiceComponent* Service = FindHostService(World);
		FString Message;
		if (Service) Report(Command, Service->DebugSetQuestState(FName(*Args[0]), State, bRewards, Message), Message);
	}

	FAutoConsoleCommandWithWorldAndArgs ListCommand(TEXT("PD.Quest.List"),
		TEXT("[필터] 의뢰별 상태(잠김/수락가능/진행/목표달성/완료)와 선행 조건 출력(개발용)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (const UPDServiceComponent* Service = FindHostService(World))
			{
				TArray<FString> Lines;
				Service->DebugDescribeQuests(Args.IsEmpty() ? FString() : Args[0], Lines);
				for (const FString& Line : Lines) UE_LOG(LogPDSession, Display, TEXT("PD.Quest.List  %s"), *Line);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs AcceptCommand(TEXT("PD.Quest.Accept"),
		TEXT("<QuestId> 의뢰를 강제로 수락합니다(선행 무시, 수락 아이템은 보관함 지급). 호스트 전용 개발 명령."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			SetState(Args, World, EState::Accepted, TEXT("PD.Quest.Accept"));
		}));

	FAutoConsoleCommandWithWorldAndArgs GoalCommand(TEXT("PD.Quest.Goal"),
		TEXT("<QuestId> 의뢰 목표를 달성 상태로 만듭니다(제출만 남음, 제출 재료는 별도). 호스트 전용 개발 명령."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			SetState(Args, World, EState::GoalCompleted, TEXT("PD.Quest.Goal"));
		}));

	FAutoConsoleCommandWithWorldAndArgs CompleteCommand(TEXT("PD.Quest.Complete"),
		TEXT("<QuestId> [Rewards] 의뢰를 완료 처리합니다. 해금은 항상, 돈·보상 아이템은 Rewards일 때만. 호스트 전용 개발 명령."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			SetState(Args, World, EState::Completed, TEXT("PD.Quest.Complete"));
		}));

	FAutoConsoleCommandWithWorldAndArgs JumpCommand(TEXT("PD.Quest.JumpTo"),
		TEXT("<QuestId> [Accept|Goal|Complete] 선행 의뢰를 모두 완료하고 대상 의뢰를 지정 상태(기본 Accept)로 둡니다. 호스트 전용 개발 명령."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			EState State = EState::Accepted;
			if (Args.IsEmpty() || Args.Num() > 2 || (Args.Num() == 2 && !ParseState(Args[1], State)))
			{
				UE_LOG(LogPDSession, Display, TEXT("Usage: PD.Quest.JumpTo <QuestId> [Accept|Goal|Complete]"));
				return;
			}
			UPDServiceComponent* Service = FindHostService(World);
			FString Message;
			if (Service) Report(TEXT("PD.Quest.JumpTo"), Service->DebugJumpToQuest(FName(*Args[0]), State, Message), Message);
		}));

	FAutoConsoleCommandWithWorldAndArgs ResetCommand(TEXT("PD.Quest.Reset"),
		TEXT("<QuestId|All> 의뢰 기록을 지웁니다. All은 전체 의뢰·이벤트 기록을 지우고 해금도 다시 계산합니다. 호스트 전용 개발 명령."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() != 1)
			{
				UE_LOG(LogPDSession, Display, TEXT("Usage: PD.Quest.Reset <QuestId|All>"));
				return;
			}
			UPDServiceComponent* Service = FindHostService(World);
			FString Message;
			const FName Id = Args[0].Equals(TEXT("All"), ESearchCase::IgnoreCase) ? NAME_None : FName(*Args[0]);
			if (Service) Report(TEXT("PD.Quest.Reset"), Service->DebugResetQuest(Id, Message), Message);
		}));

	FAutoConsoleCommandWithWorldAndArgs RecalcCommand(TEXT("PD.Quest.RecalcUnlocks"),
		TEXT("완료 기록 기준으로 의뢰가 주는 아이템·서비스·지역 해금을 다시 맞춥니다. 호스트 전용 개발 명령."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			UPDServiceComponent* Service = FindHostService(World);
			FString Message;
			if (Service) Report(TEXT("PD.Quest.RecalcUnlocks"), Service->DebugRecalcQuestUnlocks(Message), Message);
		}));
}

#endif
