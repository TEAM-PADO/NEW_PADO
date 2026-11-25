// Copyright PADO. All Rights Reserved.
#include "NPC/Service/PDQuestEvaluation.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceRuntimeState.h"
#include "NPC/PDServiceNPC.h"
#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"

bool PDQuestEvaluation::AppendItemGrants(const UPDItemCatalog& Catalog, const TArray<FPDServiceQuestItem>& Items,
	FPDInventoryServiceTransaction& Transaction)
{
	for (const auto& Grant : Items)
	{
		const auto Tag = FGameplayTag::RequestGameplayTag(Grant.ItemId, false);
		const auto* Definition = Tag.IsValid() ? Catalog.FindDefinition(Tag) : nullptr;
		if (!Definition || Grant.Count <= 0 || Definition->MaxStackSize <= 0 ||
			(int64(Grant.Count) + Definition->MaxStackSize - 1) / Definition->MaxStackSize + Transaction.Grant.Num() > 256)
			return false;
		for (int32 Remaining = Grant.Count; Remaining > 0;)
		{
			const int32 Count = FMath::Min(Remaining, Definition->MaxStackSize);
			Transaction.Grant.Add(FPDItemInstance::MakeNew(Tag, Count));
			Remaining -= Count;
		}
	}
	return true;
}

EPDServiceResultCode PDQuestEvaluation::ResultCode(const EPDQuestBlockReason Reason)
{
	switch (Reason)
	{
	case EPDQuestBlockReason::None: return EPDServiceResultCode::Success;
	case EPDQuestBlockReason::AlreadyCompleted: return EPDServiceResultCode::AlreadyCompleted;
	case EPDQuestBlockReason::NotAccepted: return EPDServiceResultCode::NotAccepted;
	case EPDQuestBlockReason::MissingMaterials:
	case EPDQuestBlockReason::ObjectivesIncomplete: return EPDServiceResultCode::NotEnoughItems;
	case EPDQuestBlockReason::RewardSpace: return EPDServiceResultCode::NoSpace;
	case EPDQuestBlockReason::NotInStation: return EPDServiceResultCode::NotInCamp;
	case EPDQuestBlockReason::ReadyLocked: return EPDServiceResultCode::ReadyLocked;
	default: return EPDServiceResultCode::InvalidRequest;
	}
}

void PDQuestEvaluation::Block(FPDQuestEvaluation& Evaluation, const EPDQuestBlockReason Reason)
{
	Evaluation.Reason = Reason;
	Evaluation.ResultCode = ResultCode(Reason);
	Evaluation.bCanSubmit = Reason == EPDQuestBlockReason::None;
}

const TCHAR* PDQuestEvaluation::Diagnostic(const EPDQuestBlockReason Reason)
{
	switch(Reason)
	{
	case EPDQuestBlockReason::NotInStation:return TEXT("No station context or station exchange is unavailable");
	case EPDQuestBlockReason::ReadyLocked:return TEXT("Player is ready");
	case EPDQuestBlockReason::ProfileLoading:return TEXT("Session profile is not ready");
	case EPDQuestBlockReason::ProgressLoading:return TEXT("NPC progress restore is not complete");
	case EPDQuestBlockReason::VendorUnavailable:return TEXT("NPC session is closed, mismatched or inaccessible");
	case EPDQuestBlockReason::MissingMaterials:return TEXT("Quest submission materials are missing");
	case EPDQuestBlockReason::ObjectivesIncomplete:return TEXT("Quest objectives are incomplete");
	case EPDQuestBlockReason::RewardSpace:return TEXT("Quest reward delivery has insufficient space");
	default:return TEXT("Quest submission evaluation rejected");
	}
}

FPDQuestEvaluation PDQuestEvaluation::Evaluate(const FName Id, const FPDServiceQuestData* Quest,
	const FPDServiceRuntimeState& State, const UPDInventoryComponent* Inventory)
{
	FPDQuestEvaluation Out; Out.QuestId = Id;
	if (!Quest || Id.IsNone()) return Out;
	Out.bExists = true; Out.NpcId = Quest->NpcId;
	Out.bCompleted = State.CompletedQuests.Contains(Id);
	Out.bAccepted = State.AcceptedQuests.Contains(Id) && !Out.bCompleted;
	Out.bGoalReached = Out.bCompleted || State.GoalCompletedQuests.Contains(Id);
	const auto* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	const bool bInventoryKnown = Inventory && Catalog && Inventory->GetContainer().GetSlotCapacity() > 0;
	bool bValid = true;
	TSet<FName> Materials, Objectives;
	for (int32 Index = 0; Index < Quest->Materials.Num(); ++Index)
	{
		const auto& Definition = Quest->Materials[Index];
		const auto Tag = FGameplayTag::RequestGameplayTag(Definition.ItemId, false);
		const bool bDefined = Tag.IsValid() && Definition.Count > 0 && !Materials.Contains(Definition.ItemId);
		bValid &= bDefined && (!Catalog || Catalog->FindDefinition(Tag));
		Materials.Add(Definition.ItemId);
		auto& Goal = Out.Goals.AddDefaulted_GetRef();
		Goal.Id = Definition.ItemId; Goal.bMaterial = true; Goal.DefinitionIndex = Index; Goal.Required = Definition.Count;
		Goal.bKnown = Out.bCompleted || (bInventoryKnown && bDefined && Catalog->FindDefinition(Tag));
		Goal.Current = Out.bCompleted ? Goal.Required : Goal.bKnown ? Inventory->CountForQuestSubmission(Tag) : 0;
		Goal.bMet = Goal.bKnown && Goal.Required > 0 && Goal.Current >= Goal.Required;
		if (Goal.bKnown && !Goal.bMet && bDefined) Out.Missing.Add({Tag, FMath::Max(0, Goal.Required - Goal.Current)});
	}
	for (int32 Index = 0; Index < Quest->Objectives.Num(); ++Index)
	{
		const auto& Definition = Quest->Objectives[Index];
		const bool bDefined = !Definition.Id.IsNone() && Definition.Count > 0 && !Objectives.Contains(Definition.Id);
		Objectives.Add(Definition.Id); bValid &= bDefined;
		const auto* Stored = State.QuestObjectives.FindByPredicate([&](const auto& Value) { return Value.QuestId == Id && Value.ObjectiveId == Definition.Id; });
		auto& Goal = Out.Goals.AddDefaulted_GetRef();
		Goal.Id = Definition.Id; Goal.DefinitionIndex = Index; Goal.Required = Definition.Count; Goal.bKnown = bDefined;
		Goal.Current = Out.bCompleted ? Goal.Required : Stored ? FMath::Max(Stored->Count, 0) : 0;
		Goal.bMet = Goal.bKnown && Goal.Current >= Goal.Required;
	}
	Out.bGoalsMet = Out.bCompleted || (Out.bAccepted && (!Quest->bAutoAccept || !Quest->Objectives.IsEmpty())
		&& bValid && !Out.Goals.ContainsByPredicate([](const auto& Goal) { return !Goal.bMet; }));
	const auto Stop = [&](EPDQuestBlockReason Reason) { Block(Out, Reason); return Out; };
	if (Out.bCompleted) return Stop(EPDQuestBlockReason::AlreadyCompleted);
	if (Quest->bAutoAccept && Quest->Objectives.IsEmpty()) return Stop(EPDQuestBlockReason::AutomaticQuest);
	if (!Out.bAccepted) return Stop(EPDQuestBlockReason::NotAccepted);
	if (!bInventoryKnown) return Stop(EPDQuestBlockReason::InventoryLoading);
	if (!bValid) return Stop(EPDQuestBlockReason::InvalidDefinition);
	if (!Out.Missing.IsEmpty()) return Stop(EPDQuestBlockReason::MissingMaterials);
	if (!Out.bGoalsMet) return Stop(EPDQuestBlockReason::ObjectivesIncomplete);
	if (State.Revision == MAX_int64 || Quest->RewardMoney < 0 || State.Money > MAX_int64 - Quest->RewardMoney)
		return Stop(EPDQuestBlockReason::InvalidDefinition);
	Out.Submission.ExpectedRevision = Inventory->GetRevision();
	Out.Submission.bConsumeQuestSafePocket = true;
	for (const auto& Material : Quest->Materials)
		Out.Submission.Consume.Add(FGameplayTag::RequestGameplayTag(Material.ItemId, false), Material.Count);
	if (!Quest->Rewards.IsEmpty() && (!Catalog || !AppendItemGrants(*Catalog, Quest->Rewards, Out.Submission)))
		return Stop(EPDQuestBlockReason::InvalidDefinition);
	for (FName Unlock : Quest->UnlockItems)
		if (!FGameplayTag::RequestGameplayTag(Unlock, false).IsValid()) return Stop(EPDQuestBlockReason::InvalidDefinition);
	bool bStash = false;
	const auto Planned = Inventory->PreviewServiceTransaction(Out.Submission, bStash);
	if (Planned != EPDItemContainerResult::Success)
		return Stop(Planned == EPDItemContainerResult::NotEnoughSlots || Planned == EPDItemContainerResult::OverWeight
			? EPDQuestBlockReason::RewardSpace : EPDQuestBlockReason::InvalidDefinition);
	Out.bReadyToSubmit = true;
	Block(Out, EPDQuestBlockReason::None);
	return Out;
}

EPDQuestBlockReason UPDServiceComponent::GetServiceAvailability(const FName NpcId) const
{
	const auto* Controller = Cast<APDPlayerController>(GetOwner());
	const auto* Commands = Controller ? Controller->GetInventoryCommandComponent() : nullptr;
	return GetServiceAvailability(NpcId, Commands ? Cast<APDServiceNPC>(Commands->GetOpenedService()) : nullptr);
}

EPDQuestBlockReason UPDServiceComponent::GetServiceAvailability(const FName NpcId, const APDServiceNPC* NPC) const
{
	const auto* Controller = Cast<APDPlayerController>(GetOwner());
	const auto* Station = GetWorld() ? GetWorld()->GetGameState<APDStationGameState>() : nullptr;
	if (!Controller || !Station) return EPDQuestBlockReason::NotInStation;
	const auto* Commands = Controller->GetInventoryCommandComponent();
	if (Commands && Commands->IsStationServiceLocked()) return EPDQuestBlockReason::ReadyLocked;
	if (!Station->CanExchangeItems(Controller->PlayerState)) return EPDQuestBlockReason::NotInStation;
	if (!Controller->IsSessionProfileReady()) return EPDQuestBlockReason::ProfileLoading;
	if (!AllowsServiceByPersistence()) return EPDQuestBlockReason::ProgressLoading;
	if (!Commands || !IsValid(NPC) || NPC->GetDataHandle().RowName != NpcId || !Commands->CanAccessService(*NPC))
		return EPDQuestBlockReason::VendorUnavailable;
	return EPDQuestBlockReason::None;
}

FPDQuestEvaluation UPDServiceComponent::EvaluateQuest(const FName QuestId) const
{
	const auto* Controller = Cast<APlayerController>(GetOwner());
	const auto* Inventory = Controller && Controller->PlayerState ? Controller->PlayerState->FindComponentByClass<UPDInventoryComponent>() : nullptr;
	const auto* Table = GetServiceQuests();
	const auto* Quest = Table ? Table->FindRow<FPDServiceQuestData>(QuestId, TEXT("Quest evaluation"), false) : nullptr;
	auto Result = PDQuestEvaluation::Evaluate(QuestId, Quest, RuntimeState, Inventory);
	if (Result.bExists && Result.bAccepted && !Result.bCompleted)
	{
		const auto Availability = GetServiceAvailability(Result.NpcId);
		if (Availability != EPDQuestBlockReason::None) PDQuestEvaluation::Block(Result, Availability);
		else
		{
			const auto* NPC = Cast<APDServiceNPC>(Controller->FindComponentByClass<UPDInventoryCommandComponent>()->GetOpenedService());
			if (!NPC->GetData() || !NPC->GetData()->Quests.Contains(QuestId)) PDQuestEvaluation::Block(Result, EPDQuestBlockReason::VendorUnavailable);
		}
	}
	return Result;
}
