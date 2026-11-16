#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "NPC/PDServiceNPC.h"
#include "Character/PDPlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/Struct/PDInventoryServiceTransaction.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"

bool UPDServiceComponent::IsQuestRequirementMet(const FPDServiceQuestRequirement& Requirement) const
{
	if(Requirement.State==EPDServiceQuestState::GoalCompleted) return AreQuestGoalsMet(Requirement.QuestId);
	// A completed quest leaves AcceptedQuests, so Accepted also checks CompletedQuests.
	return RuntimeState.CompletedQuests.Contains(Requirement.QuestId)
		|| (Requirement.State == EPDServiceQuestState::Accepted && RuntimeState.AcceptedQuests.Contains(Requirement.QuestId));
}

bool UPDServiceComponent::HasQuestPrerequisite(const FPDServiceQuestData& Quest) const
{
	return Quest.Prerequisites.IsEmpty() || Quest.Prerequisites.ContainsByPredicate([this](const FPDServiceQuestPrerequisite& Group)
	{
		return !Group.AllOf.IsEmpty() && !Group.AllOf.ContainsByPredicate([this](const FPDServiceQuestRequirement& Requirement)
		{
			return !IsQuestRequirementMet(Requirement);
		});
	});
}

bool UPDServiceComponent::HasUnlockedRegion(FName RegionId) const
{
	return !RegionId.IsNone() && AllowsServiceByPersistence() && RuntimeState.UnlockedRegions.Contains(RegionId);
}

void UPDServiceComponent::FindQuestsUnlockingRegion(FName RegionId, TArray<FName>& OutQuestIds) const
{
	OutQuestIds.Reset();
	const UDataTable* Quests = GetServiceQuests();
	if (!Quests || RegionId.IsNone()) return;
	Quests->ForeachRow<FPDServiceQuestData>(TEXT("Region unlock"), [RegionId, &OutQuestIds](const FName& Id, const FPDServiceQuestData& Quest)
	{
		if (Quest.UnlockRegions.Contains(RegionId) || Quest.GoalUnlockRegions.Contains(RegionId)) OutQuestIds.Add(Id);
	});
}

UPDServiceComponent* UPDServiceComponent::Find(const APlayerState* PlayerState)
{
	const APlayerController* Controller = PlayerState ? PlayerState->GetPlayerController() : nullptr;
	return Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
}

TArray<FName> UPDServiceComponent::GetEffectiveUnlockedRegions() const
{
	return AllowsServiceByPersistence() ? RuntimeState.UnlockedRegions : TArray<FName>();
}

void UPDServiceComponent::NotifyRegionUnlocksIfChanged(const TArray<FName>& Before)
{
	const TArray<FName> After = GetEffectiveUnlockedRegions();
	const bool bSame = Before.Num() == After.Num() && !After.ContainsByPredicate([&Before](FName Id) { return !Before.Contains(Id); });
	if (!bSame) OnUnlockedRegionsChanged.Broadcast(*this);
}

FPDServiceResult UPDServiceComponent::ExecuteProgress(const FPDServiceRequest& Request, const APDServiceNPC& NPC)
{
	FPDServiceResult Result;
	Result.RequestId = Request.RequestId;
	Result.Service = Request.Service;
	Result.NewRevision = RuntimeState.Revision;
	Result.Code = EPDServiceResultCode::InvalidRequest;
	const auto Fail = [&Result](EPDServiceResultCode Code, const TCHAR* Error)
	{
		Result.Code = Code;
		Result.Error = Error;
		return Result;
	};
	const TArray<FName> RegionsBefore = GetEffectiveUnlockedRegions();
	if (RuntimeState.Revision == MAX_int64) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Progress revision exhausted"));
	if (Request.ViewRevision != RuntimeState.Revision) return Fail(EPDServiceResultCode::StaleRevision, TEXT("NPC progress changed"));
	const APDPlayerController* Controller = Cast<APDPlayerController>(GetOwner());
	UPDInventoryComponent* Inventory = Controller && Controller->PlayerState ? Controller->PlayerState->FindComponentByClass<UPDInventoryComponent>() : nullptr;
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	FPDServiceRuntimeState Next = RuntimeState;
	++Next.Revision;
	FPDInventoryServiceTransaction Transaction;
	Transaction.ExpectedRevision = Inventory ? Inventory->GetRevision() : INDEX_NONE;

	const auto Consume = [&](FName Id, int32 Count) -> bool
	{
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Id, false);
		if (!Catalog || !Tag.IsValid() || Count <= 0 || !Catalog->FindDefinition(Tag) || Transaction.Consume.Contains(Tag)) return false;
		const int64 Owned = static_cast<int64>(Inventory->CountByItemId(Tag)) + Inventory->CountInStash(Tag);
		if (Owned < Count) Result.Missing.Add({Tag, static_cast<int32>(Count - Owned)});
		Transaction.Consume.Add(Tag, Count);
		return true;
	};
	if (Request.Service == EPDServiceType::QuestAccept || Request.Service == EPDServiceType::QuestSubmit)
	{
		const UDataTable* Quests = GetServiceQuests();
		const FPDServiceQuestData* Quest = Quests ? Quests->FindRow<FPDServiceQuestData>(Request.DefinitionId, TEXT("NPC quest"), false) : nullptr;
		const FPDNPCData* NPCData = NPC.GetData();
		if (!Quest || !NPCData || !NPCData->Quests.Contains(Request.DefinitionId) || Quest->NpcId != Request.NpcId)
			return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Quest does not belong to this NPC"));
		if (Quest->bAutoAccept && (Quest->Objectives.IsEmpty() || Request.Service==EPDServiceType::QuestAccept))
			return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Automatic quest acceptance is owned by progression"));
		if (RuntimeState.CompletedQuests.Contains(Request.DefinitionId)) return Fail(EPDServiceResultCode::AlreadyCompleted, TEXT("Quest already completed"));
		// Acceptance is the durable entitlement. Updated prerequisites must not strand an already accepted quest.
		if (Request.Service == EPDServiceType::QuestAccept && !HasQuestPrerequisite(*Quest))
			return Fail(EPDServiceResultCode::PrerequisiteMissing, TEXT("Quest prerequisite is missing"));
		if (Request.Service == EPDServiceType::QuestAccept)
		{
			if (RuntimeState.AcceptedQuests.Contains(Request.DefinitionId)) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Quest already accepted"));
			Next.AcceptedQuests.AddUnique(Request.DefinitionId);
			RuntimeState = MoveTemp(Next);
			RefreshQuestGoals(false);
			// No inventory change, so no fake inventory commit: capture right after the progress commit under the guard.
			CaptureCommit(Request, Inventory);
			Result.Code = EPDServiceResultCode::Success;
			Result.NewRevision = RuntimeState.Revision;
			Result.InventoryRevision = Inventory ? Inventory->GetRevision() : 0;
			OnRuntimeChanged.Broadcast();
			NotifyRegionUnlocksIfChanged(RegionsBefore);
			return Result;
		}
		if (!RuntimeState.AcceptedQuests.Contains(Request.DefinitionId)) return Fail(EPDServiceResultCode::NotAccepted, TEXT("Quest was not accepted"));
		if(!Quest->Objectives.IsEmpty() && !AreQuestGoalsMet(Request.DefinitionId))
			return Fail(EPDServiceResultCode::NotEnoughItems,TEXT("Quest objectives are incomplete"));
		if(Quest->RewardMoney<0 || Next.Money>MAX_int64-Quest->RewardMoney)
			return Fail(EPDServiceResultCode::InvalidRequest,TEXT("Quest money reward is invalid or would overflow"));
		Next.Money+=Quest->RewardMoney;
		for (const FPDServiceQuestItem& Item : Quest->Materials)
		{
			if (!Consume(Item.ItemId, Item.Count)) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Material definition is unavailable or duplicated"));
		}
		if (!Catalog) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Inventory catalog is unavailable"));
		for (const FPDServiceQuestItem& Item : Quest->Rewards)
		{
			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Item.ItemId, false);
			const UPDItemDefinition* Definition = Catalog->FindDefinition(Tag);
			if (!Definition || Item.Count <= 0 || Definition->MaxStackSize <= 0) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Reward definition is unavailable"));
			int32 Remaining = Item.Count;
			if ((static_cast<int64>(Remaining) + Definition->MaxStackSize - 1) / Definition->MaxStackSize + Transaction.Grant.Num() > 256)
				return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Reward batch too large"));
			while (Remaining > 0)
			{
				const int32 Count = FMath::Min(Remaining, Definition->MaxStackSize);
				Transaction.Grant.Add(FPDItemInstance::MakeNew(Tag, Count));
				Remaining -= Count;
			}
		}
		for (FName Item : Quest->UnlockItems)
		{
			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Item, false);
			if (!Tag.IsValid()) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Unlock tag is not registered; no progress was discarded"));
			Next.UnlockedItems.AddTag(Tag);
		}
		for (FName Id : Quest->UnlockServices) Next.UnlockedServices.AddUnique(Id);
		for (FName Id : Quest->UnlockRegions) Next.UnlockedRegions.AddUnique(Id);
		Next.AcceptedQuests.Remove(Request.DefinitionId);
		Next.CompletedQuests.AddUnique(Request.DefinitionId);
		Next.GoalCompletedQuests.AddUnique(Request.DefinitionId);
	}
	else if (Request.Service == EPDServiceType::ResearchUpgrade)
	{
		if (!RuntimeState.UnlockedServices.Contains(FName(TEXT("Research")))) return Fail(EPDServiceResultCode::Locked, TEXT("Research service is locked"));
		const UDataTable* Research = GetServiceResearch();
		const FPDServiceResearchData* Row = Research ? Research->FindRow<FPDServiceResearchData>(Request.DefinitionId, TEXT("NPC research"), false) : nullptr;
		if (!Row || Row->Values.IsEmpty() || Row->Values.Num() != Row->Costs.Num()) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Invalid research definition"));
		const int32 Level = RuntimeState.GetResearchLevel(Request.DefinitionId);
		if (Level < 0 || Level > Row->Costs.Num()) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Invalid research level"));
		if (Level == Row->Costs.Num()) return Fail(EPDServiceResultCode::MaxLevel, TEXT("Research is already at maximum"));
		if (!FMath::IsFinite(Row->Values[Level]) || !Consume(Row->CostItemId, Row->Costs[Level])) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Research cost definition is unavailable"));
		Next.SetResearchLevel(Request.DefinitionId, Level + 1);
		// Combat/capacity effects are not applied by the NPC service.
	}
	else return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Unsupported progress service"));
	if (!Result.Missing.IsEmpty()) return Fail(EPDServiceResultCode::NotEnoughItems, TEXT("Progress materials are missing"));
	if (!Inventory) return Fail(EPDServiceResultCode::InvalidRequest, TEXT("Inventory is unavailable"));
	bool bStash = false;
	const EPDItemContainerResult Applied = Inventory->ServerApplyServiceTransaction(Transaction, bStash, [this, &Next, &Request, Inventory]
	{
		RuntimeState = MoveTemp(Next);
		RefreshQuestGoals(false);
		CaptureCommit(Request, Inventory);
	});
	if (Applied != EPDItemContainerResult::Success)
	{
		const bool bSpace = Applied == EPDItemContainerResult::OverWeight || Applied == EPDItemContainerResult::NotEnoughSlots;
		return Fail(bSpace ? EPDServiceResultCode::NoSpace : EPDServiceResultCode::InvalidRequest, TEXT("Progress transaction rejected without changes"));
	}
	Result.Code = EPDServiceResultCode::Success;
	Result.DeliveredTo = Transaction.Grant.IsEmpty() ? EPDServiceDelivery::None : bStash ? EPDServiceDelivery::Stash : EPDServiceDelivery::Inventory;
	Result.NewRevision = RuntimeState.Revision;
	Result.InventoryRevision = Inventory->GetRevision();
	OnRuntimeChanged.Broadcast();
	NotifyRegionUnlocksIfChanged(RegionsBefore);
	return Result;
}
