// Copyright PADO. All Rights Reserved.
#include "NPC/Service/PDServiceComponent.h"

#include "Inventory/PDInventoryComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"

namespace PDServicePersistence
{
	constexpr int32 FinishedAttemptCapacity = 16;

	FPDServiceRestoreResult Make(EPDServiceRestoreCode Code, const FString& Error = FString())
	{
		FPDServiceRestoreResult Result;
		Result.Code = Code;
		Result.Error = Error;
		return Result;
	}

	bool SameNames(const TArray<FName>& A, const TArray<FName>& B)
	{
		// Arrays are sets (validated unique), so order does not matter.
		return A.Num() == B.Num() && !A.ContainsByPredicate([&B](FName Id) { return !B.Contains(Id); });
	}

	int32 LevelOf(const TArray<FPDServiceResearchLevel>& Levels, FName Id)
	{
		const FPDServiceResearchLevel* Entry = Levels.FindByPredicate([Id](const FPDServiceResearchLevel& Value) { return Value.ResearchId == Id; });
		return Entry ? Entry->Level : 0;
	}

	bool SameResearch(const TArray<FPDServiceResearchLevel>& A, const TArray<FPDServiceResearchLevel>& B)
	{
		// A missing entry is level 0.
		for (const FPDServiceResearchLevel& Entry : A) if (LevelOf(B, Entry.ResearchId) != Entry.Level) return false;
		for (const FPDServiceResearchLevel& Entry : B) if (LevelOf(A, Entry.ResearchId) != Entry.Level) return false;
		return true;
	}

	bool SameProgress(const FPDServiceProgressData& A, const FPDServiceProgressData& B)
	{
		return A.Money == B.Money && A.Revision == B.Revision
			&& A.UnlockedItems.Num() == B.UnlockedItems.Num() && A.UnlockedItems.HasAllExact(B.UnlockedItems)
			&& SameNames(A.AcceptedQuests, B.AcceptedQuests) && SameNames(A.CompletedQuests, B.CompletedQuests)
			&& SameNames(A.UnlockedServices, B.UnlockedServices) && SameNames(A.UnlockedRegions, B.UnlockedRegions)
			&& SameResearch(A.ResearchLevels, B.ResearchLevels)
			&& SameNames(A.GoalCompletedQuests,B.GoalCompletedQuests) && A.QuestObjectives==B.QuestObjectives
			&& A.QuestHistory==B.QuestHistory && A.QuestRaidId==B.QuestRaidId && A.ResolvedQuestRaidId==B.ResolvedQuestRaidId
			&& A.ProcessedQuestEvents==B.ProcessedQuestEvents;
	}

	bool HasUniqueNames(const TArray<FName>& Names, const TCHAR* Field, FString& OutError)
	{
		TSet<FName> Seen;
		for (FName Id : Names)
		{
			bool bDuplicate = false;
			Seen.Add(Id, &bDuplicate);
			if (Id.IsNone() || bDuplicate)
			{
				OutError = FString::Printf(TEXT("%s has an empty or duplicate ID '%s'"), Field, *Id.ToString());
				return false;
			}
		}
		return true;
	}
}

EPDServiceRestoreCode UPDServiceComponent::CheckContext(const FPDServicePersistenceContext& Context) const
{
	if (!bPersistenceBound) return EPDServiceRestoreCode::NotPrepared;
	if (Context.SessionId != BoundContext.SessionId || Context.ProfileId != BoundContext.ProfileId
		|| Context.RequestContextId != BoundContext.RequestContextId)
	{
		return EPDServiceRestoreCode::InvalidContext;
	}
	return Context.RestoreGenerationId == BoundContext.RestoreGenerationId ? EPDServiceRestoreCode::Success : EPDServiceRestoreCode::StaleContext;
}

FPDServiceProgressData UPDServiceComponent::MakeProgressData() const
{
	FPDServiceProgressData Progress;
	Progress.Money = RuntimeState.Money;
	Progress.Revision = RuntimeState.Revision;
	Progress.AcceptedQuests = RuntimeState.AcceptedQuests;
	Progress.CompletedQuests = RuntimeState.CompletedQuests;
	Progress.GoalCompletedQuests=RuntimeState.GoalCompletedQuests;
	Progress.QuestObjectives=RuntimeState.QuestObjectives;
	Progress.QuestHistory=RuntimeState.QuestHistory;
	Progress.QuestRaidId=RuntimeState.QuestRaidId;
	Progress.ResolvedQuestRaidId=RuntimeState.ResolvedQuestRaidId;
	Progress.ProcessedQuestEvents=RuntimeState.ProcessedQuestEvents;
	Progress.UnlockedItems = RuntimeState.UnlockedItems;
	Progress.UnlockedServices = RuntimeState.UnlockedServices;
	Progress.UnlockedRegions = RuntimeState.UnlockedRegions;
	Progress.ResearchLevels = RuntimeState.ResearchLevels;
	return Progress;
}

EPDServiceRestoreCode UPDServiceComponent::ValidateProgress(const FPDServiceProgressData& Progress, FString& OutError) const
{
	using namespace PDServicePersistence;
	if (Progress.SchemaVersion > FPDServiceProgressData::CurrentSchemaVersion)
	{
		OutError = FString::Printf(TEXT("Schema version %d is newer than %d"), Progress.SchemaVersion, FPDServiceProgressData::CurrentSchemaVersion);
		return EPDServiceRestoreCode::UnsupportedVersion;
	}
	if(!Progress.ValidateObjectiveState(OutError)) return EPDServiceRestoreCode::InvalidData;
	if (Progress.SchemaVersion < 1 || Progress.Money < 0 || Progress.Revision < 0)
	{
		OutError = TEXT("Schema version, money or revision is out of range");
		return EPDServiceRestoreCode::InvalidData;
	}
	if (!HasUniqueNames(Progress.AcceptedQuests, TEXT("AcceptedQuests"), OutError) || !HasUniqueNames(Progress.CompletedQuests, TEXT("CompletedQuests"), OutError)
		|| !HasUniqueNames(Progress.UnlockedServices, TEXT("UnlockedServices"), OutError) || !HasUniqueNames(Progress.UnlockedRegions, TEXT("UnlockedRegions"), OutError))
	{
		return EPDServiceRestoreCode::InvalidData;
	}
	if (const FName* Both = Progress.AcceptedQuests.FindByPredicate([&Progress](FName Id) { return Progress.CompletedQuests.Contains(Id); }))
	{
		OutError = FString::Printf(TEXT("Quest '%s' is both accepted and completed"), *Both->ToString());
		return EPDServiceRestoreCode::InvalidData;
	}
	const auto* ObjectiveDefinitions=GetServiceQuests();
	const auto* TargetDefinitions=Progress.QuestHistory.IsEmpty() ? nullptr : GetQuestTargets();
	for(const auto& History:Progress.QuestHistory)
	{
		const auto* Target=TargetDefinitions ? TargetDefinitions->FindRow<FPDQuestTargetData>(History.TargetId,TEXT("Restore quest event history"),false) : nullptr;
		if(!Target || Target->Type!=History.Type)
		{
			OutError=TEXT("Saved event target is absent from the registry; original retained");
			return EPDServiceRestoreCode::UnknownDefinition;
		}
	}
	for(const auto& P:Progress.QuestObjectives)
	{
		const auto* Q=ObjectiveDefinitions ? ObjectiveDefinitions->FindRow<FPDServiceQuestData>(P.QuestId,TEXT("Restore quest objective"),false) : nullptr;
		const auto* Goal=Q ? Q->Objectives.FindByPredicate([&](const auto& G){return G.Id==P.ObjectiveId;}) : nullptr;
		if(!Goal || P.VisitedTargets.ContainsByPredicate([&](FName Id){return !Goal->Targets.Contains(Id);}))
		{
			OutError=TEXT("Saved objective/visit ID is not in the current quest definition; original retained");
			return EPDServiceRestoreCode::UnknownDefinition;
		}
	}
	TSet<FName> ResearchIds;
	for (const FPDServiceResearchLevel& Entry : Progress.ResearchLevels)
	{
		bool bDuplicate = false;
		ResearchIds.Add(Entry.ResearchId, &bDuplicate);
		if (Entry.ResearchId.IsNone() || bDuplicate || Entry.Level < 0)
		{
			OutError = FString::Printf(TEXT("Research '%s' is empty, duplicated or negative"), *Entry.ResearchId.ToString());
			return EPDServiceRestoreCode::InvalidData;
		}
	}
	const FGameplayTag ItemRoot = FGameplayTag::RequestGameplayTag(TEXT("Item.Id"), false);
	for (const FGameplayTag& Tag : Progress.UnlockedItems)
	{
		// Item IDs only: a parent tag or display name is not an item permission.
		if (ItemRoot.IsValid() && (!Tag.MatchesTag(ItemRoot) || Tag == ItemRoot))
		{
			OutError = FString::Printf(TEXT("Unlocked item '%s' is not an Item.Id tag"), *Tag.ToString());
			return EPDServiceRestoreCode::InvalidData;
		}
	}

	const UDataTable* Quests = GetServiceQuests();
	const UDataTable* Research = GetServiceResearch();
	if (!Quests || !Research)
	{
		OutError = TEXT("NPC quest/research definition tables are unavailable");
		return EPDServiceRestoreCode::UnknownDefinition;
	}
	// Reserved service/region IDs are the ones the current quest data can grant (e.g. Research, Region_Next).
	// They stay valid even when the region itself is not offered yet.
	TSet<FName> KnownServices;
	TSet<FName> KnownRegions;
	for (const FName Row : Quests->GetRowNames())
	{
		if (const FPDServiceQuestData* Quest = Quests->FindRow<FPDServiceQuestData>(Row, TEXT("NPC restore"), false))
		{
			KnownServices.Append(Quest->UnlockServices);
			KnownRegions.Append(Quest->UnlockRegions);
			KnownRegions.Append(Quest->GoalUnlockRegions);
		}
	}
	const auto FindUnknown = [](const TArray<FName>& Names, const TFunctionRef<bool(FName)> IsKnown) -> const FName*
	{
		return Names.FindByPredicate([&IsKnown](FName Id) { return !IsKnown(Id); });
	};
	const auto IsQuest = [Quests](FName Id) { return Quests->FindRow<FPDServiceQuestData>(Id, TEXT("NPC restore"), false) != nullptr; };
	const FName* Unknown = FindUnknown(Progress.AcceptedQuests, IsQuest);
	Unknown = Unknown ? Unknown : FindUnknown(Progress.CompletedQuests, IsQuest);
	Unknown = Unknown ? Unknown : FindUnknown(Progress.GoalCompletedQuests, IsQuest);
	Unknown = Unknown ? Unknown : FindUnknown(Progress.UnlockedServices, [&KnownServices](FName Id) { return KnownServices.Contains(Id); });
	Unknown = Unknown ? Unknown : FindUnknown(Progress.UnlockedRegions, [&KnownRegions](FName Id) { return KnownRegions.Contains(Id); });
	if (Unknown)
	{
		OutError = FString::Printf(TEXT("'%s' is not in the current NPC data; original kept, services stay blocked"), *Unknown->ToString());
		return EPDServiceRestoreCode::UnknownDefinition;
	}
	for (const FPDServiceResearchLevel& Entry : Progress.ResearchLevels)
	{
		const FPDServiceResearchData* Row = Research->FindRow<FPDServiceResearchData>(Entry.ResearchId, TEXT("NPC restore"), false);
		if (!Row)
		{
			OutError = FString::Printf(TEXT("Research '%s' is not in the current NPC data"), *Entry.ResearchId.ToString());
			return EPDServiceRestoreCode::UnknownDefinition;
		}
		if (Entry.Level > Row->Costs.Num())
		{
			// Not clamped: an over-maximum level is reported, never silently lowered.
			OutError = FString::Printf(TEXT("Research '%s' level %d exceeds the current maximum %d"), *Entry.ResearchId.ToString(), Entry.Level, Row->Costs.Num());
			return EPDServiceRestoreCode::InvalidData;
		}
	}
	return EPDServiceRestoreCode::Success;
}

FPDServiceRestoreResult UPDServiceComponent::BeginProgressRestore(const FPDServicePersistenceContext& Context)
{
	using namespace PDServicePersistence;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return Make(EPDServiceRestoreCode::NotAuthority);
	if (!Context.SessionId.IsValid() || !Context.ProfileId.IsValid() || !Context.RestoreGenerationId.IsValid())
	{
		return Make(EPDServiceRestoreCode::InvalidContext, TEXT("Session, profile and restore generation are required"));
	}
	if (bExecuting) return Make(EPDServiceRestoreCode::Busy, TEXT("A service request is executing"));
	const TArray<FName> RegionsBefore = GetEffectiveUnlockedRegions();
	const bool bSameOwner =bPersistenceBound && Context.SessionId == BoundContext.SessionId && Context.ProfileId == BoundContext.ProfileId;
	const FGuid RequestContextId = bSameOwner ? BoundContext.RequestContextId : FGuid::NewGuid();
	if (!bSameOwner)
	{
		// A new request context replaces the result cache with it. HighestRequestId stays: client IDs only grow,
		// so a request still in flight from the old context is never executed again.
		RecentResults.Reset();
		bHasRestoredProgress = false;
	}
	// Notifications for earlier generations are ignored; core re-sends what applies to the new context.
	Receipts.Reset();
	BoundContext = Context;
	BoundContext.RequestContextId = RequestContextId;
	bPersistenceBound = true;
	bProgressRestored = false;
	RestorePhase = ERestorePhase::Begun;
	PreparationId.Invalidate();
	PreparedProgress = FPDServiceProgressData();
	FPDServiceRestoreResult Result = Make(EPDServiceRestoreCode::Success);
	Result.RequestContextId = RequestContextId;
	NotifyRegionUnlocksIfChanged(RegionsBefore);
	return Result;
}

FPDServiceRestoreResult UPDServiceComponent::PrepareProgressRestore(const FPDServicePersistenceContext& Context, const FPDServiceProgressData& Progress)
{
	using namespace PDServicePersistence;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return Make(EPDServiceRestoreCode::NotAuthority);
	const EPDServiceRestoreCode ContextCode = CheckContext(Context);
	if (ContextCode != EPDServiceRestoreCode::Success) return Make(ContextCode, TEXT("Context does not match the bound restore"));
	if (bExecuting) return Make(EPDServiceRestoreCode::Busy, TEXT("A service request is executing"));
	if (RestorePhase != ERestorePhase::Begun && RestorePhase != ERestorePhase::Prepared)
	{
		return Make(EPDServiceRestoreCode::NotPrepared, TEXT("Begin must precede Prepare"));
	}
	// A failed Prepare leaves no usable copy behind.
	RestorePhase = ERestorePhase::Begun;
	PreparationId.Invalidate();
	FString Error;
	const EPDServiceRestoreCode Code = ValidateProgress(Progress, Error);
	if (Code != EPDServiceRestoreCode::Success) return Make(Code, Error);
	if (bHasRestoredProgress)
	{
		const FPDServiceProgressData Current = MakeProgressData();
		if (Progress.Revision < Current.Revision || (Progress.Revision == Current.Revision && !SameProgress(Progress, Current)))
		{
			return Make(EPDServiceRestoreCode::RevisionConflict, TEXT("Older revision, or different values at the same revision, after services ran"));
		}
	}
	PreparedProgress = Progress;
	PreparationId = FGuid::NewGuid();
	RestorePhase = ERestorePhase::Prepared;
	FPDServiceRestoreResult Result = Make(EPDServiceRestoreCode::Success);
	Result.PreparationId = PreparationId;
	Result.RequestContextId = BoundContext.RequestContextId;
	return Result;
}

FPDServiceRestoreResult UPDServiceComponent::ApplyPreparedProgressRestore(const FPDServicePersistenceContext& Context, const FGuid& InPreparationId)
{
	using namespace PDServicePersistence;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return Make(EPDServiceRestoreCode::NotAuthority);
	const EPDServiceRestoreCode ContextCode = CheckContext(Context);
	if (ContextCode != EPDServiceRestoreCode::Success) return Make(ContextCode, TEXT("Context does not match the bound restore"));
	if (bExecuting) return Make(EPDServiceRestoreCode::Busy, TEXT("A service request is executing"));
	if (RestorePhase != ERestorePhase::Prepared || !InPreparationId.IsValid() || InPreparationId != PreparationId)
	{
		return Make(EPDServiceRestoreCode::NotPrepared, TEXT("No prepared copy for this token"));
	}
	RestorePhase = ERestorePhase::Applied;
	FPDServiceRestoreResult Result = Make(EPDServiceRestoreCode::NoChange);
	Result.PreparationId = PreparationId;
	Result.RequestContextId = BoundContext.RequestContextId;
	if (SameProgress(PreparedProgress, MakeProgressData())) return Result;
	// Plain value replacement: no costs, rewards, quest events, revision bump or commit notification.
	RuntimeState.Money = PreparedProgress.Money;
	RuntimeState.Revision = PreparedProgress.Revision;
	RuntimeState.AcceptedQuests = PreparedProgress.AcceptedQuests;
	RuntimeState.CompletedQuests = PreparedProgress.CompletedQuests;
	RuntimeState.GoalCompletedQuests=PreparedProgress.GoalCompletedQuests;
	RuntimeState.QuestObjectives=PreparedProgress.QuestObjectives;
	RuntimeState.QuestHistory=PreparedProgress.QuestHistory;
	RuntimeState.QuestRaidId=PreparedProgress.QuestRaidId;
	RuntimeState.ResolvedQuestRaidId=PreparedProgress.ResolvedQuestRaidId;
	RuntimeState.ProcessedQuestEvents=PreparedProgress.ProcessedQuestEvents;
	RuntimeState.UnlockedItems = PreparedProgress.UnlockedItems;
	RuntimeState.UnlockedServices = PreparedProgress.UnlockedServices;
	RuntimeState.UnlockedRegions = PreparedProgress.UnlockedRegions;
	RuntimeState.ResearchLevels = PreparedProgress.ResearchLevels;
	OnRuntimeChanged.Broadcast();
	Result.Code = EPDServiceRestoreCode::Success;
	return Result;
}

FPDServiceRestoreResult UPDServiceComponent::CompleteProgressRestore(const FPDServicePersistenceContext& Context, const FGuid& InPreparationId)
{
	using namespace PDServicePersistence;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return Make(EPDServiceRestoreCode::NotAuthority);
	const EPDServiceRestoreCode ContextCode = CheckContext(Context);
	if (ContextCode != EPDServiceRestoreCode::Success) return Make(ContextCode, TEXT("Context does not match the bound restore"));
	if (RestorePhase != ERestorePhase::Applied || !InPreparationId.IsValid() || InPreparationId != PreparationId)
	{
		return Make(EPDServiceRestoreCode::NotPrepared, TEXT("Apply must succeed before Complete"));
	}
	if (!OnProgressCommitted.IsBound())
	{
		// Services may only open once core receives every committed copy.
		return Make(EPDServiceRestoreCode::NotPrepared, TEXT("Core has not subscribed to OnProgressCommitted"));
	}
	const TArray<FName> RegionsBefore = GetEffectiveUnlockedRegions();
	bProgressRestored = true;
	bHasRestoredProgress = true;
	RestorePhase = ERestorePhase::Completed;
	FPDServiceRestoreResult Result = Make(EPDServiceRestoreCode::Success);
	Result.PreparationId = PreparationId;
	Result.RequestContextId = BoundContext.RequestContextId;
	NotifyRegionUnlocksIfChanged(RegionsBefore);
	return Result;
}

void UPDServiceComponent::AbortProgressRestore(const FPDServicePersistenceContext& Context)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || CheckContext(Context) != EPDServiceRestoreCode::Success) return;
	// Services stay blocked until a new Begin…Complete. Items are not rolled back here; core coordinates that.
	const TArray<FName> RegionsBefore = GetEffectiveUnlockedRegions();
	bProgressRestored = false;
	RestorePhase = ERestorePhase::None;
	PreparationId.Invalidate();
	PreparedProgress = FPDServiceProgressData();
	NotifyRegionUnlocksIfChanged(RegionsBefore);
}

bool UPDServiceComponent::TryMakeProgressSnapshot(FPDServiceProgressData& OutProgress) const
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !bProgressRestored) return false;
	OutProgress = MakeProgressData();
	return true;
}

void UPDServiceComponent::CaptureCommit(const FPDServiceRequest& Request, const UPDInventoryComponent* Inventory)
{
	if (!OnProgressCommitted.IsBound()) return;
	FPDServiceCommittedSnapshot& Committed = PendingCommit.Emplace();
	Committed.Context = BoundContext;
	Committed.NpcRequestId = Request.RequestId;
	Committed.Service = Request.Service;
	Committed.NpcId = Request.NpcId;
	Committed.Progress = MakeProgressData();
	if (Inventory) Committed.Items = Inventory->MakeSnapshot();
}

bool UPDServiceComponent::NotifyCheckpointAccepted(const FPDServiceCheckpointReceipt& Receipt)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || CheckContext(Receipt.Context) != EPDServiceRestoreCode::Success
		|| Receipt.NpcRequestId <= 0 || !Receipt.ResultId.IsValid() || Receipt.NpcRevision < 0 || Receipt.NpcRevision > RuntimeState.Revision)
	{
		return false;
	}
	for (const FReceiptRecord& Record : Receipts)
	{
		if (Record.Receipt.NpcRequestId == Receipt.NpcRequestId || Record.Receipt.ResultId == Receipt.ResultId)
		{
			// The same acceptance again is fine; a different ResultId/revision never overwrites the first one.
			return Record.Receipt.NpcRequestId == Receipt.NpcRequestId && Record.Receipt.ResultId == Receipt.ResultId
				&& Record.Receipt.NpcRevision == Receipt.NpcRevision;
		}
	}
	if (Receipts.Num() == ReceiptCapacity) Receipts.RemoveAt(0);
	FReceiptRecord& Record = Receipts.AddDefaulted_GetRef();
	Record.Receipt = Receipt;
	Record.Latest.Receipt = Receipt;
	// Accepted but not scheduled yet: the owner sees "저장 대기", never "저장 완료".
	SendSaveStateToOwner(Record.Latest);
	return true;
}

bool UPDServiceComponent::NotifyFileSaveState(const FPDServiceSaveNotification& Notification)
{
	using namespace PDServicePersistence;
	if (!GetOwner() || !GetOwner()->HasAuthority() || CheckContext(Notification.Receipt.Context) != EPDServiceRestoreCode::Success) return false;
	FReceiptRecord* Record = Receipts.FindByPredicate([&Notification](const FReceiptRecord& Entry)
	{
		return Entry.Receipt.NpcRequestId == Notification.Receipt.NpcRequestId;
	});
	if (!Record || Record->Receipt.ResultId != Notification.Receipt.ResultId || Record->Receipt.NpcRevision != Notification.Receipt.NpcRevision) return false;
	FPDServiceSaveNotification& Latest = Record->Latest;
	if (Notification.State == EPDServiceFileSaveState::NotScheduled)
	{
		if (Notification.SaveRequestId != 0 || Latest.SaveRequestId != 0) return false;
		Latest = Notification;
		SendSaveStateToOwner(Latest);
		return true;
	}
	// A finished attempt never changes again (a late Pending after Saved/Failed is ignored).
	if (Notification.SaveRequestId <= 0 || Record->FinishedAttempts.Contains(Notification.SaveRequestId)) return false;
	if (Notification.State == EPDServiceFileSaveState::Pending)
	{
		// A retry starts as a new attempt and supersedes an unfinished one.
		Latest = Notification;
		SendSaveStateToOwner(Latest);
		return true;
	}
	// Saved/Failed of an older, superseded attempt must not finish the newest one.
	const bool bOtherAttemptActive = Latest.State == EPDServiceFileSaveState::Pending && Latest.SaveRequestId != Notification.SaveRequestId;
	if (bOtherAttemptActive) return false;
	Latest = Notification;
	if (Record->FinishedAttempts.Num() == FinishedAttemptCapacity) Record->FinishedAttempts.RemoveAt(0);
	Record->FinishedAttempts.Add(Notification.SaveRequestId);
	SendSaveStateToOwner(Latest);
	return true;
}

void UPDServiceComponent::SendSaveStateToOwner(const FPDServiceSaveNotification& Notification)
{
	FPDServiceSaveNotification ForOwner = Notification;
	ForOwner.Error.Reset();
	ClientServiceSaveState(ForOwner);
}

const FPDServiceSaveNotification* UPDServiceComponent::FindSaveNotification(const int64 NpcRequestId) const
{
	const FReceiptRecord* Record = Receipts.FindByPredicate([NpcRequestId](const FReceiptRecord& Entry) { return Entry.Receipt.NpcRequestId == NpcRequestId; });
	return Record ? &Record->Latest : nullptr;
}

#if !UE_BUILD_SHIPPING
bool UPDServiceComponent::SetDebugFakeCore(const bool bEnable)
{
	using namespace PDServicePersistence;
	if (!GetOwner() || !GetOwner()->HasAuthority() || bExecuting) return false;
	if (!bEnable)
	{
		// The restored state stays; only the automatic acceptance stops.
		OnProgressCommitted.Remove(DebugCoreHandle);
		DebugCoreHandle.Reset();
		return true;
	}
	if (DebugCoreHandle.IsValid()) return true;
	DebugCoreHandle = OnProgressCommitted.AddWeakLambda(this, [this](const FPDServiceCommittedSnapshot& Snapshot)
	{
		// Like core: accept every committed copy into session state right away. File saves come from SendDebugFileSaveState.
		FPDServiceCheckpointReceipt Receipt;
		Receipt.Context = Snapshot.Context;
		Receipt.NpcRequestId = Snapshot.NpcRequestId;
		Receipt.NpcRevision = Snapshot.Progress.Revision;
		Receipt.ResultId = FGuid::NewGuid();
		NotifyCheckpointAccepted(Receipt);
	});
	FPDServicePersistenceContext Context = BoundContext;
	if (!bPersistenceBound)
	{
		Context.SessionId = FGuid::NewGuid();
		Context.ProfileId = FGuid::NewGuid();
	}
	Context.RestoreGenerationId = FGuid::NewGuid();
	// Restore the current session values so nothing changes except that the save path is now bound.
	FPDServiceRestoreResult Result = BeginProgressRestore(Context);
	Context.RequestContextId = Result.RequestContextId;
	if (Result.Code == EPDServiceRestoreCode::Success) Result = PrepareProgressRestore(Context, MakeProgressData());
	const FGuid Preparation = Result.PreparationId;
	if (Result.Code == EPDServiceRestoreCode::Success) Result = ApplyPreparedProgressRestore(Context, Preparation);
	if (Result.Code == EPDServiceRestoreCode::Success || Result.Code == EPDServiceRestoreCode::NoChange) Result = CompleteProgressRestore(Context, Preparation);
	if (Result.Code == EPDServiceRestoreCode::Success) return true;
	OnProgressCommitted.Remove(DebugCoreHandle);
	DebugCoreHandle.Reset();
	return false;
}

bool UPDServiceComponent::SendDebugFileSaveState(const EPDServiceFileSaveState State)
{
	if (Receipts.IsEmpty() || State == EPDServiceFileSaveState::NotScheduled) return false;
	const FReceiptRecord& Record = Receipts.Last();
	FPDServiceSaveNotification Notification;
	Notification.Receipt = Record.Receipt;
	Notification.State = State;
	const bool bActive = Record.Latest.State == EPDServiceFileSaveState::Pending;
	Notification.SaveRequestId = State == EPDServiceFileSaveState::Pending || !bActive ? ++DebugSaveAttempt : Record.Latest.SaveRequestId;
	if (State == EPDServiceFileSaveState::Failed)
	{
		Notification.Failure = EPDServiceFileSaveFailure::WriteFailed;
		Notification.Error = TEXT("Debug save failure");
	}
	return NotifyFileSaveState(Notification);
}
#endif
