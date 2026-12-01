#include "Core/Profile/PDSessionProfileSubsystem.h"

#include "Core/Raid/Struct/PDRaidResultPresentation.h"

#include "Character/PDPlayerState.h"
#include "Character/PDResearchComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "NPC/Service/PDServiceComponent.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

namespace PDSessionProfiles
{
	/** NPC 자체의 접수 이력과 같은 규모로 제한하며, 제거된 요청은 상한 ID로 재접수를 막습니다. */
	constexpr int32 MaxNPCReceipts = 128;

	/** 수신 끝점이 옛 Pending에 머문 동안 끝난 새 시도는 기존 API의 Pending→완료 순서로 재전달합니다. */
	void DeliverNPCFileState(UPDServiceComponent* Services, const FPDSessionNPCReceipt& Entry)
	{
		if (!Services->NotifyCheckpointAccepted(Entry.Receipt) || Entry.FileSave.State == EPDServiceFileSaveState::NotScheduled) { return; }
		const FPDServiceSaveNotification* Current = Services->FindSaveNotification(Entry.Receipt.NpcRequestId);
		if (Current && Current->State == EPDServiceFileSaveState::Pending && Current->SaveRequestId != Entry.FileSave.SaveRequestId
			&& Entry.FileSave.State != EPDServiceFileSaveState::Pending)
		{
			FPDServiceSaveNotification Pending = Entry.FileSave;
			Pending.State = EPDServiceFileSaveState::Pending;
			Pending.Failure = EPDServiceFileSaveFailure::None;
			Pending.Error.Reset();
			Services->NotifyFileSaveState(Pending);
		}
		Services->NotifyFileSaveState(Entry.FileSave);
	}

	/** 값 사본을 정규화해 집합 순서 차이는 허용하고 같은 요청의 다른 내용만 구분합니다. */
	FString MakeNPCFingerprint(FPDServiceCommittedSnapshot Snapshot)
	{
		Snapshot.Context.RestoreGenerationId.Invalidate();
		const auto SortNames = [](TArray<FName>& Names)
		{
			Names.Sort([](FName A, FName B) { return A.LexicalLess(B); });
		};
		SortNames(Snapshot.Progress.AcceptedQuests);
		SortNames(Snapshot.Progress.CompletedQuests);
		SortNames(Snapshot.Progress.UnlockedServices);
		SortNames(Snapshot.Progress.UnlockedRegions);
		SortNames(Snapshot.Progress.GoalCompletedQuests);
		for(auto& P:Snapshot.Progress.QuestObjectives) SortNames(P.VisitedTargets);
		Snapshot.Progress.QuestObjectives.Sort([](const auto& A,const auto& B)
			{return A.QuestId==B.QuestId ? A.ObjectiveId.LexicalLess(B.ObjectiveId) : A.QuestId.LexicalLess(B.QuestId);});
		Snapshot.Progress.QuestHistory.Sort([](const auto& A,const auto& B)
			{return A.Type==B.Type ? A.TargetId.LexicalLess(B.TargetId) : A.Type<B.Type;});
		Snapshot.Progress.ProcessedQuestEvents.Sort([](const FGuid& A,const FGuid& B){return A.ToString()<B.ToString();});
		Snapshot.Progress.ResearchLevels.RemoveAll([](const FPDServiceResearchLevel& Entry) { return Entry.Level == 0; });
		Snapshot.Progress.ResearchLevels.Sort([](const FPDServiceResearchLevel& A, const FPDServiceResearchLevel& B)
		{
			return A.ResearchId.LexicalLess(B.ResearchId);
		});
		TArray<FGameplayTag> Tags;
		Snapshot.Progress.UnlockedItems.GetGameplayTagArray(Tags);
		Tags.Sort([](const FGameplayTag& A, const FGameplayTag& B) { return A.GetTagName().LexicalLess(B.GetTagName()); });
		Snapshot.Progress.UnlockedItems.Reset();
		for (FGameplayTag Tag : Tags) { Snapshot.Progress.UnlockedItems.AddTag(Tag); }
		const auto SortItems = [](TArray<FPDItemContainerEntry>& Entries)
		{
			Entries.Sort([](const FPDItemContainerEntry& A, const FPDItemContainerEntry& B) { return A.SlotIndex < B.SlotIndex; });
		};
		SortItems(Snapshot.Items.Inventory);
		SortItems(Snapshot.Items.Equipment);
		SortItems(Snapshot.Items.Stash);
		SortItems(Snapshot.Items.SafePocket);
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes);
		FObjectAndNameAsStringProxyArchive Archive(Writer, false);
		FPDServiceCommittedSnapshot::StaticStruct()->SerializeItem(Archive, &Snapshot, nullptr);
		return FMD5::HashBytes(Bytes.GetData(), Bytes.Num());
	}
	/** 서버 전용 API가 소유 클라이언트의 복제 사본을 상태 원본으로 사용하지 않도록 검사합니다. */
	bool IsServerInventory(const UPDInventoryComponent* Inventory)
	{
		const AActor* Owner = Inventory ? Inventory->GetOwner() : nullptr;
		return Owner && Owner->HasAuthority() && Owner->GetNetMode() != NM_Client;
	}

	FPDRaidResultItem MakeResultItem(const FPDItemInstance& Item, const int32 Quantity = INDEX_NONE)
	{
		FPDRaidResultItem Result;
		Result.InstanceId = Item.InstanceId;
		Result.ItemId = Item.ItemId;
		Result.Quantity = Quantity == INDEX_NONE ? Item.Quantity : Quantity;
		Result.LoadedAmmo = Item.LoadedAmmo;
		Result.LoadedAmmoItemId = Item.LoadedAmmoItemId;
		return Result;
	}

	void AppendSnapshotItems(const FPDPersonalItemSnapshot& Snapshot, TArray<FPDItemInstance>& OutItems, const bool bIncludeStash = true)
	{
		const auto Append = [&OutItems](const TArray<FPDItemContainerEntry>& Entries)
		{
			for (const FPDItemContainerEntry& Entry : Entries)
			{
				if (Entry.Item.IsSet()) { OutItems.Add(Entry.Item); }
			}
		};
		Append(Snapshot.Inventory);
		Append(Snapshot.Equipment);
		if (bIncludeStash) { Append(Snapshot.Stash); }
		Append(Snapshot.SafePocket);
	}

	int32 SumQuantity(const TArray<FPDRaidResultItem>& Items)
	{
		int32 Total = 0;
		for (const FPDRaidResultItem& Item : Items) { Total += FMath::Max(0, Item.Quantity); }
		return Total;
	}

	/**
	 * 동일 개체 ID를 먼저 맞춰 무기 장전탄 변경을 획득·손실로 잘못 표시하지 않습니다.
	 * 분할·병합처럼 새 ID가 생긴 나머지는 종류별 총 수량으로 비교합니다.
	 */
	void BuildItemDelta(const TArray<FPDItemInstance>& Before, const TArray<FPDItemInstance>& After,
		TArray<FPDRaidResultItem>& OutAcquired, TArray<FPDRaidResultItem>& OutLost)
	{
		TMap<FGuid, int32> BeforeById;
		TMap<FGuid, int32> AfterById;
		for (int32 Index = 0; Index < Before.Num(); ++Index)
		{
			if (Before[Index].InstanceId.IsValid()) { BeforeById.Add(Before[Index].InstanceId, Index); }
		}
		for (int32 Index = 0; Index < After.Num(); ++Index)
		{
			if (After[Index].InstanceId.IsValid()) { AfterById.Add(After[Index].InstanceId, Index); }
		}

		TSet<int32> MatchedBefore;
		TSet<int32> MatchedAfter;
		for (const TPair<FGuid, int32>& Pair : BeforeById)
		{
			const int32* AfterIndex = AfterById.Find(Pair.Key);
			if (!AfterIndex) { continue; }
			const FPDItemInstance& BeforeItem = Before[Pair.Value];
			const FPDItemInstance& AfterItem = After[*AfterIndex];
			if (BeforeItem.ItemId != AfterItem.ItemId) { continue; }
			MatchedBefore.Add(Pair.Value);
			MatchedAfter.Add(*AfterIndex);
			if (AfterItem.Quantity > BeforeItem.Quantity)
			{
				OutAcquired.Add(MakeResultItem(AfterItem, AfterItem.Quantity - BeforeItem.Quantity));
			}
			else if (BeforeItem.Quantity > AfterItem.Quantity)
			{
				OutLost.Add(MakeResultItem(BeforeItem, BeforeItem.Quantity - AfterItem.Quantity));
			}
		}

		struct FTypeTotal { int32 Quantity = 0; FPDItemInstance Sample; };
		TMap<FGameplayTag, FTypeTotal> RemainingBefore;
		TMap<FGameplayTag, FTypeTotal> RemainingAfter;
		const auto Accumulate = [](const TArray<FPDItemInstance>& Items, const TSet<int32>& Matched, TMap<FGameplayTag, FTypeTotal>& Totals)
		{
			for (int32 Index = 0; Index < Items.Num(); ++Index)
			{
				if (Matched.Contains(Index)) { continue; }
				const FPDItemInstance& Item = Items[Index];
				if (!Item.IsSet()) { continue; }
				FTypeTotal& Total = Totals.FindOrAdd(Item.ItemId);
				if (Total.Quantity == 0) { Total.Sample = Item; }
				Total.Quantity += Item.Quantity;
			}
		};
		Accumulate(Before, MatchedBefore, RemainingBefore);
		Accumulate(After, MatchedAfter, RemainingAfter);
		TSet<FGameplayTag> Types;
		for (const TPair<FGameplayTag, FTypeTotal>& Pair : RemainingBefore) { Types.Add(Pair.Key); }
		for (const TPair<FGameplayTag, FTypeTotal>& Pair : RemainingAfter) { Types.Add(Pair.Key); }
		for (const FGameplayTag& ItemId : Types)
		{
			const FTypeTotal* BeforeTotal = RemainingBefore.Find(ItemId);
			const FTypeTotal* AfterTotal = RemainingAfter.Find(ItemId);
			const int32 BeforeQuantity = BeforeTotal ? BeforeTotal->Quantity : 0;
			const int32 AfterQuantity = AfterTotal ? AfterTotal->Quantity : 0;
			if (AfterQuantity > BeforeQuantity)
			{
				OutAcquired.Add(MakeResultItem(AfterTotal->Sample, AfterQuantity - BeforeQuantity));
			}
		}
		// ID가 달라진 채 남은 수량만 상쇄하고, 잃은 각 슬롯은 원래 ID·장전 상태로 표시한다.
		for (int32 Index = 0; Index < Before.Num(); ++Index)
		{
			const FPDItemInstance& Item = Before[Index];
			if (MatchedBefore.Contains(Index) || !Item.IsSet()) { continue; }
			FTypeTotal* AfterTotal = RemainingAfter.Find(Item.ItemId);
			const int32 Kept = AfterTotal ? FMath::Min(AfterTotal->Quantity, Item.Quantity) : 0;
			if (AfterTotal) { AfterTotal->Quantity -= Kept; }
			if (Item.Quantity > Kept) { OutLost.Add(MakeResultItem(Item, Item.Quantity - Kept)); }
		}
	}
}

bool UPDSessionProfileSubsystem::IsWithinTransportLimits(const FPDPersonalItemSnapshot& Snapshot)
{
	/** 프로토타입 창고 200칸을 포함하는 전송 상한이며 실제 슬롯 규칙은 기존 검증 API가 담당합니다. */
	constexpr int32 MaxEntries = 512;
	return int64(Snapshot.Inventory.Num()) + Snapshot.Equipment.Num() + Snapshot.Stash.Num() + Snapshot.SafePocket.Num() + Snapshot.Quickslots.Num() <= MaxEntries;
}

void UPDSessionProfileSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ResetSession();
}

void UPDSessionProfileSubsystem::ResetSession()
{
	Profiles.Reset();
	SessionId = FGuid::NewGuid();
}

bool UPDSessionProfileSubsystem::RegisterProfile(const FString& ParticipantId, const FPDProfileData& Submitted, UPDInventoryComponent* Inventory, FString& OutError)
{
	OutError.Reset();
	if (ParticipantId.IsEmpty() || !Submitted.ProfileId.IsValid() || Submitted.ProfileRevision <= 0 || Submitted.ActiveRaidId.IsValid()
		|| !PDSessionProfiles::IsServerInventory(Inventory) || !IsWithinTransportLimits(Submitted.Items))
	{
		OutError = TEXT("참가자, 프로필 식별자와 서버 인벤토리가 필요합니다.");
		return false;
	}
	if (!FPDProfileData::ValidatePersistentProgress(Submitted.NPCProgress, Submitted.LastSelectedAbility, OutError))
	{
		return false;
	}
	if (const FPDSessionPlayerProfile* Existing = Profiles.Find(ParticipantId))
	{
		if (Existing->ProfileId != Submitted.ProfileId)
		{
			OutError = TEXT("세션 중 개인 프로필을 교체할 수 없습니다.");
			return false;
		}
		return true;
	}
	if (Submitted.bHasItemSnapshot && !Inventory->ServerApplySnapshot(Submitted.Items, OutError, true))
	{
		return false;
	}
	FPDSessionPlayerProfile NewProfile;
	NewProfile.ProfileId = Submitted.ProfileId;
	NewProfile.LastSavedClientRevision = Submitted.ProfileRevision;
	NewProfile.ResolvedRaidId = Submitted.ResolvedRaidId;
	NewProfile.RuntimeNPCProgress = Submitted.NPCProgress;
	NewProfile.LastSelectedAbility = Submitted.LastSelectedAbility;
	NewProfile.Clothing = Submitted.GetClothingSelection();
	/** 신규 프로필은 시작 인벤토리를 유지하고, 서버가 현재 값을 읽어 세션 사본을 만듭니다. */
	NewProfile.RuntimeItems = Inventory->MakeSnapshot();
	if (!Inventory->ValidateSnapshot(NewProfile.RuntimeItems, OutError))
	{
		return false;
	}
	Profiles.Add(ParticipantId, MoveTemp(NewProfile));
	return true;
}

bool UPDSessionProfileSubsystem::InitializeNPCProfile(const FString& ParticipantId, const FPDProfileData* Submitted,
	UPDInventoryComponent* Inventory, UPDServiceComponent* Services, FString& OutError)
{
	OutError.Reset();
	const APlayerController* Owner = Services ? Cast<APlayerController>(Services->GetOwner()) : nullptr;
	const FPDSessionPlayerProfile* Existing = Profiles.Find(ParticipantId);
	if (ParticipantId.IsEmpty() || !SessionId.IsValid() || !PDSessionProfiles::IsServerInventory(Inventory)
		|| !Owner || Owner->PlayerState.Get() != Inventory->GetOwner() || !Services->OnProgressCommitted.IsBound()
		|| InitializingNPCParticipants.Contains(ParticipantId) || (!Existing && !Submitted)
		|| (Existing && Submitted && Existing->ProfileId != Submitted->ProfileId))
	{
		OutError = TEXT("같은 소유자의 서버 물품·NPC·프로필과 확정 결과 구독이 필요합니다.");
		return false;
	}
	if (Existing && Existing->LastRestoredNPCInventory.Get() == Inventory && Existing->LastNPCRestoreWorld.Get() == Services->GetWorld()
		&& Services->IsProgressRestored()
		&& Existing->NPCContext == Services->GetPersistenceContext())
	{
		return true;
	}
	InitializingNPCParticipants.Add(ParticipantId);
	ON_SCOPE_EXIT { InitializingNPCParticipants.Remove(ParticipantId); };
	const FPDServiceProgressData Progress = Existing ? Existing->RuntimeNPCProgress : Submitted->NPCProgress;
	const FName Ability = Existing ? Existing->LastSelectedAbility : Submitted->LastSelectedAbility;
	const bool bApplyItems = Existing ? Existing->LastRestoredNPCInventory.Get() != Inventory : Submitted->bHasItemSnapshot;
	const FPDPersonalItemSnapshot Items = Existing ? Existing->RuntimeItems
		: Submitted->bHasItemSnapshot ? Submitted->Items : Inventory->MakeSnapshot();
	const FGuid ProfileId = Existing ? Existing->ProfileId : Submitted->ProfileId;
	if (!ProfileId.IsValid() || (!Existing && (Submitted->ProfileRevision <= 0 || Submitted->ActiveRaidId.IsValid()))
		|| !IsWithinTransportLimits(Items) || !FPDProfileData::ValidatePersistentProgress(Progress, Ability, OutError))
	{
		if (OutError.IsEmpty()) { OutError = TEXT("복원할 개인 진행·물품 형식이 올바르지 않습니다."); }
		return false;
	}
	FPDServicePersistenceContext Context;
	Context.SessionId = SessionId;
	Context.ProfileId = ProfileId;
	Context.RestoreGenerationId = FGuid::NewGuid();
	FPDServiceRestoreResult Result = Services->BeginProgressRestore(Context);
	if (!Result.IsSuccess())
	{
		OutError = Result.Error;
		return false;
	}
	Context.RequestContextId = Result.RequestContextId;
	bool bCompleted = false;
	ON_SCOPE_EXIT { if (!bCompleted) { Services->AbortProgressRestore(Context); } };
	Result = Services->PrepareProgressRestore(Context, Progress);
	if (!Result.IsSuccess())
	{
		OutError = Result.Error;
		return false;
	}
	Result = Services->ApplyPreparedProgressRestore(Context, Result.PreparationId);
	if (!Result.IsSuccess())
	{
		OutError = Result.Error;
		return false;
	}
	/** 같은 진행의 재적용은 변경 알림이 없으므로 기존 연구 API로 구독·용량을 명시적으로 갱신합니다. */
	if (const APDPlayerState* PlayerState = Cast<APDPlayerState>(Inventory->GetOwner()))
	{
		UPDResearchComponent* Research = PlayerState->GetResearchComponent();
		Research->RefreshServiceBinding();
		Research->RefreshEffects();
	}
	/** 연구 기본 용량을 먼저 확정하고, 저장된 가방·조끼 용량은 기존 스냅샷 검사가 계산합니다. */
	if (!Inventory->ValidateSnapshot(Items, OutError)) { return false; }
	if (Existing)
	{
		if (bApplyItems && !RestoreRuntime(ParticipantId, Inventory, OutError)) { return false; }
	}
	else if (!RegisterProfile(ParticipantId, *Submitted, Inventory, OutError))
	{
		return false;
	}
	FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	if (!Profile || SessionId != Context.SessionId || Profile->ProfileId != Context.ProfileId)
	{
		OutError = TEXT("복원 도중 세션 또는 프로필이 변경됐습니다.");
		return false;
	}
	if (Profile->NPCContext.RequestContextId != Context.RequestContextId)
	{
		Profile->LastNPCRequestId = 0;
	}
	Profile->NPCContext = Context;
	for (FPDSessionNPCReceipt& Entry : Profile->NPCReceipts)
	{
		/** 새 컴포넌트의 다른 요청 문맥에 옛 요청 번호를 이식하지 않습니다. */
		if (Entry.Receipt.Context.RequestContextId == Context.RequestContextId)
		{
			Entry.Receipt.Context = Context;
			Entry.FileSave.Receipt = Entry.Receipt;
		}
	}
	for (FPDServiceCheckpointReceipt& Receipt : Profile->Checkpoint.NPCReceipts)
	{
		if (Receipt.Context.RequestContextId == Context.RequestContextId) { Receipt.Context = Context; }
	}
	Result = Services->CompleteProgressRestore(Context, Result.PreparationId);
	if (!Result.IsSuccess())
	{
		OutError = Result.Error;
		return false;
	}
	Profile->LastRestoredNPCInventory = Inventory;
	Profile->LastNPCRestoreWorld = Services->GetWorld();
	Profile->NPCServiceEndpoint = Services;
	bCompleted = true;
	ReplayNPCFileSaveStates(ParticipantId);
	return true;
}

bool UPDSessionProfileSubsystem::AcceptNPCCommittedSnapshot(const FString& ParticipantId, const FPDServiceCommittedSnapshot& Snapshot,
	const UPDInventoryComponent* Inventory, FPDServiceCheckpointReceipt& OutReceipt, FString& OutError)
{
	OutReceipt = FPDServiceCheckpointReceipt();
	OutError.Reset();
	FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	if (!Profile || !PDSessionProfiles::IsServerInventory(Inventory) || InitializingNPCParticipants.Contains(ParticipantId)
		|| Profile->LastRestoredNPCInventory.Get() != Inventory || Profile->LastNPCRestoreWorld.Get() != Inventory->GetWorld()
		|| !Profile->NPCContext.RequestContextId.IsValid() || Snapshot.Context != Profile->NPCContext
		|| Snapshot.Context.SessionId != SessionId || Snapshot.Context.ProfileId != Profile->ProfileId
		|| Snapshot.NpcRequestId <= 0 || Snapshot.NpcId.IsNone()
		|| Snapshot.Service <= EPDServiceType::None || Snapshot.Service >= EPDServiceType::SaveRetry
		|| !IsWithinTransportLimits(Snapshot.Items)
		|| !FPDProfileData::ValidatePersistentProgress(Snapshot.Progress, Profile->LastSelectedAbility, OutError)
		|| !Inventory->ValidateSnapshot(Snapshot.Items, OutError))
	{
		if (OutError.IsEmpty()) { OutError = TEXT("현재 소유자·문맥의 유효한 NPC 확정 사본이 아닙니다."); }
		return false;
	}
	const FString Fingerprint = PDSessionProfiles::MakeNPCFingerprint(Snapshot);
	if (const FPDSessionNPCReceipt* Previous = Profile->NPCReceipts.FindByPredicate([&Snapshot](const FPDSessionNPCReceipt& Entry)
	{
		return Entry.Receipt.NpcRequestId == Snapshot.NpcRequestId
			&& Entry.Receipt.Context.RequestContextId == Snapshot.Context.RequestContextId;
	}))
	{
		if (Previous->Fingerprint != Fingerprint)
		{
			OutError = TEXT("같은 NPC 요청 번호에 다른 확정 결과가 전달됐습니다.");
			return false;
		}
		OutReceipt = Previous->Receipt;
		return true;
	}
	const int64 Sequence = FMath::Max(Profile->LastResultSequence, Profile->Checkpoint.Sequence);
	if (Snapshot.NpcRequestId <= Profile->LastNPCRequestId || Snapshot.Progress.Revision <= Profile->RuntimeNPCProgress.Revision
		|| Sequence == MAX_int64)
	{
		OutError = TEXT("오래된 NPC 요청·진행 또는 서버 결과 순서 한도입니다.");
		return false;
	}
	FPDSessionNPCReceipt Entry;
	Entry.Receipt.Context = Snapshot.Context;
	Entry.Receipt.NpcRequestId = Snapshot.NpcRequestId;
	Entry.Receipt.NpcRevision = Snapshot.Progress.Revision;
	Entry.Receipt.ResultId = FGuid::NewGuid();
	Entry.Sequence = Sequence + 1;
	Entry.Fingerprint = Fingerprint;
	Entry.FileSave.Receipt = Entry.Receipt;
	Profile->RuntimeItems = Snapshot.Items;
	Profile->RuntimeNPCProgress = Snapshot.Progress;
	Profile->LastNPCRequestId = Snapshot.NpcRequestId;
	Profile->LastResultSequence = Entry.Sequence;
	if (Profile->NPCReceipts.Num() == PDSessionProfiles::MaxNPCReceipts) { Profile->NPCReceipts.RemoveAt(0); }
	OutReceipt = Entry.Receipt;
	Profile->NPCReceipts.Add(MoveTemp(Entry));
	return true;
}

bool UPDSessionProfileSubsystem::CaptureQuestProgress(const FString& ParticipantId,const UPDServiceComponent& Services,FString& OutError)
{
	auto* Profile=Profiles.Find(ParticipantId);
	FPDServiceProgressData Progress;
	if(!Profile || Profile->NPCServiceEndpoint.Get()!=&Services || Profile->NPCContext!=Services.GetPersistenceContext()
		|| !Services.TryMakeProgressSnapshot(Progress) || Progress.Revision<Profile->RuntimeNPCProgress.Revision
		|| !FPDProfileData::ValidatePersistentProgress(Progress,Profile->LastSelectedAbility,OutError)) return false;
	Profile->RuntimeNPCProgress=MoveTemp(Progress);
	return true;
}

void UPDSessionProfileSubsystem::ReplayNPCFileSaveStates(const FString& ParticipantId)
{
	const FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	UPDServiceComponent* Services = Profile ? Profile->NPCServiceEndpoint.Get() : nullptr;
	if (!Services || !Services->IsProgressRestored() || Services->GetPersistenceContext() != Profile->NPCContext) { return; }
	for (const FPDSessionNPCReceipt& Entry : Profile->NPCReceipts)
	{
		if (Entry.Receipt.Context == Profile->NPCContext)
		{
			PDSessionProfiles::DeliverNPCFileState(Services, Entry);
		}
	}
}

bool UPDSessionProfileSubsystem::ApplyNPCFileSaveState(const FString& ParticipantId, const FPDServiceSaveNotification& Notification)
{
	FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	if (!Profile || Notification.Receipt.Context.SessionId != SessionId || Notification.Receipt.Context.ProfileId != Profile->ProfileId
		|| Notification.State < EPDServiceFileSaveState::NotScheduled || Notification.State > EPDServiceFileSaveState::Failed
		|| Notification.Failure > EPDServiceFileSaveFailure::Other || Notification.SaveRequestId < 0
		|| (Notification.State == EPDServiceFileSaveState::NotScheduled ? Notification.SaveRequestId != 0 : Notification.SaveRequestId == 0)
		|| (Notification.State != EPDServiceFileSaveState::Failed && Notification.Failure != EPDServiceFileSaveFailure::None)) { return false; }
	FPDSessionNPCReceipt* Entry = Profile->NPCReceipts.FindByPredicate([&](const FPDSessionNPCReceipt& Candidate)
	{
		return Candidate.Receipt.ResultId == Notification.Receipt.ResultId;
	});
	if (!Entry || Entry->Receipt.Context != Notification.Receipt.Context || Entry->Receipt.NpcRequestId != Notification.Receipt.NpcRequestId
		|| Entry->Receipt.NpcRevision != Notification.Receipt.NpcRevision) { return false; }
	if (Notification.State != EPDServiceFileSaveState::NotScheduled
		&& (!Profile->Checkpoint.ResultId.IsValid() || Entry->Sequence >= Profile->Checkpoint.Sequence
			|| Entry->Receipt.NpcRevision > Profile->Checkpoint.NPCProgress.Revision)) { return false; }
	const FPDServiceSaveNotification& Previous = Entry->FileSave;
	if (Previous.State == EPDServiceFileSaveState::Saved)
	{
		return Previous.SaveRequestId == Notification.SaveRequestId && Notification.State == EPDServiceFileSaveState::Saved;
	}
	if (Notification.SaveRequestId < Previous.SaveRequestId) { return false; }
	if (Notification.SaveRequestId == Previous.SaveRequestId)
	{
		if (Notification.State == Previous.State) { return true; }
		if (Previous.State != EPDServiceFileSaveState::Pending || Notification.State == EPDServiceFileSaveState::Pending
			|| Notification.State == EPDServiceFileSaveState::NotScheduled) { return false; }
	}
	else if (Notification.State != EPDServiceFileSaveState::Pending)
	{
		/** 이동 중 이미 끝난 시도의 재전달도 허용하되 새 시도 번호의 완료만 수용합니다. */
		if (Notification.State != EPDServiceFileSaveState::Saved && Notification.State != EPDServiceFileSaveState::Failed) { return false; }
	}
	Entry->FileSave = Notification;
	Entry->FileSave.Error = Notification.Error.Left(512);
	UPDServiceComponent* Services = Profile->NPCServiceEndpoint.Get();
	if (Services && Services->IsProgressRestored() && Services->GetPersistenceContext() == Entry->Receipt.Context)
	{
		PDSessionProfiles::DeliverNPCFileState(Services, *Entry);
	}
	return true;
}

bool UPDSessionProfileSubsystem::CaptureRuntime(const FString& ParticipantId, const UPDInventoryComponent* Inventory, FString& OutError)
{
	return CaptureRuntimeInternal(ParticipantId, Inventory, OutError, false);
}

bool UPDSessionProfileSubsystem::CaptureRuntimeForRaidReturn(const FString& ParticipantId,
	const UPDInventoryComponent* Inventory, FString& OutError)
{
	return CaptureRuntimeInternal(ParticipantId, Inventory, OutError, true);
}

bool UPDSessionProfileSubsystem::CaptureRuntimeInternal(const FString& ParticipantId,
	const UPDInventoryComponent* Inventory, FString& OutError, const bool bAllowUnfinished)
{
	OutError.Reset();
	FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	if (!Profile || !PDSessionProfiles::IsServerInventory(Inventory) || InitializingNPCParticipants.Contains(ParticipantId)
		|| (!bAllowUnfinished && Profile->HasUnfinishedCheckpoint()))
	{
		OutError = TEXT("프로필 초기화와 저장 결과 확인을 완료해야 합니다.");
		return false;
	}
	if (Profile->NPCContext.RequestContextId.IsValid())
	{
		const UPDServiceComponent* Services = Profile->NPCServiceEndpoint.Get();
		if (!Services || !Services->IsProgressRestored()
			|| Profile->LastRestoredNPCInventory.Get() != Inventory || Profile->LastNPCRestoreWorld.Get() != Inventory->GetWorld()
			|| Services->GetPersistenceContext() != Profile->NPCContext
			|| Services->GetRuntimeState().Revision != Profile->RuntimeNPCProgress.Revision)
		{
			OutError = TEXT("NPC 복원 또는 확정 결과 전달이 끝난 뒤 물품·진행을 함께 보관해야 합니다.");
			return false;
		}
	}
	const FPDPersonalItemSnapshot Snapshot = Inventory->MakeSnapshot();
	if (!IsWithinTransportLimits(Snapshot))
	{
		OutError = TEXT("현재 아이템 상태가 프로토타입 전송 한도를 초과했습니다.");
		return false;
	}
	if (!Inventory->ValidateSnapshot(Snapshot, OutError))
	{
		return false;
	}
	Profile->RuntimeItems = Snapshot;
	return true;
}

bool UPDSessionProfileSubsystem::RestoreRuntime(const FString& ParticipantId, UPDInventoryComponent* Inventory, FString& OutError) const
{
	OutError.Reset();
	const FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	if (!Profile || !Inventory)
	{
		OutError = TEXT("복원할 서버 세션 프로필이 없습니다.");
		return false;
	}
	return Inventory->ServerApplySnapshot(Profile->RuntimeItems, OutError, true);
}

bool UPDSessionProfileSubsystem::CreateCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory, FPDProfileCheckpoint& OutCheckpoint, FString& OutError)
{
	return CreateCheckpointInternal(ParticipantId, Inventory, OutCheckpoint, OutError, false);
}

bool UPDSessionProfileSubsystem::CreateClothingCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
	const FPDClothingSelection& Selection, FPDProfileCheckpoint& OutCheckpoint, FString& OutError)
{
	if (!CreateCheckpoint(ParticipantId, Inventory, OutCheckpoint, OutError)) return false;
	FPDSessionPlayerProfile& Profile = Profiles.FindChecked(ParticipantId);
	Profile.Clothing = Selection;
	Profile.Checkpoint.Clothing = Selection;
	OutCheckpoint.Clothing = Selection;
	return true;
}

bool UPDSessionProfileSubsystem::CreateExitCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
	FPDProfileCheckpoint& OutCheckpoint, FString& OutError)
{
	return CreateCheckpointInternal(ParticipantId, Inventory, OutCheckpoint, OutError, true);
}

bool UPDSessionProfileSubsystem::CreateCheckpointInternal(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
	FPDProfileCheckpoint& OutCheckpoint, FString& OutError, const bool bAllowUnfinished,
	const FGuid BeginRaidId, const FGuid ResolveRaidId)
{
	const FPDSessionPlayerProfile* Existing = Profiles.Find(ParticipantId);
	if (!Existing || (BeginRaidId.IsValid() && ResolveRaidId.IsValid())
		|| (BeginRaidId.IsValid() && Existing->ResolvedRaidId == BeginRaidId)
		|| (BeginRaidId.IsValid() && Existing->ActiveRaidId.IsValid() && Existing->ActiveRaidId != BeginRaidId)
		|| (ResolveRaidId.IsValid() && Existing->ActiveRaidId.IsValid() && Existing->ActiveRaidId != ResolveRaidId)
		|| (ResolveRaidId.IsValid() && !Existing->ActiveRaidId.IsValid() && Existing->ResolvedRaidId != ResolveRaidId))
	{
		OutError = TEXT("현재 참가자의 출격에 해당하는 결과가 아닙니다.");
		return false;
	}
	if (!CaptureRuntimeInternal(ParticipantId, Inventory, OutError, bAllowUnfinished))
	{
		return false;
	}
	FPDSessionPlayerProfile& Profile = Profiles.FindChecked(ParticipantId);
	const int64 Sequence = FMath::Max(Profile.LastResultSequence, Profile.Checkpoint.Sequence);
	if (Sequence == MAX_int64)
	{
		OutError = TEXT("세션 결과 순서의 한도에 도달했습니다.");
		return false;
	}
	Profile.Checkpoint.SessionId = SessionId;
	Profile.Checkpoint.ProfileId = Profile.ProfileId;
	Profile.Checkpoint.ResultId = FGuid::NewGuid();
	Profile.LastResultSequence = Sequence + 1;
	Profile.Checkpoint.Sequence = Profile.LastResultSequence;
	Profile.Checkpoint.Items = Profile.RuntimeItems;
	Profile.Checkpoint.NPCProgress = Profile.RuntimeNPCProgress;
	Profile.Checkpoint.NPCReceipts.Reset();
	for (const FPDSessionNPCReceipt& Entry : Profile.NPCReceipts)
	{
		if (Entry.Sequence < Profile.Checkpoint.Sequence && Entry.Receipt.NpcRevision <= Profile.RuntimeNPCProgress.Revision)
		{
			Profile.Checkpoint.NPCReceipts.Add(Entry.Receipt);
		}
	}
	Profile.Checkpoint.LastSelectedAbility = Profile.LastSelectedAbility;
	Profile.Checkpoint.Clothing = Profile.Clothing;
	if (BeginRaidId.IsValid())
	{
		Profile.ActiveRaidId = BeginRaidId;
		/** 시작 저장을 갱신하면 비교 기준도 실제 출격 직전 상태로 함께 갱신합니다. */
		Profile.RaidStartSnapshotId = BeginRaidId;
		Profile.RaidStartItems = Profile.RuntimeItems;
		Profile.bHasRaidStartSnapshot = true;
	}
	if (ResolveRaidId.IsValid())
	{
		Profile.ActiveRaidId.Invalidate();
		Profile.ResolvedRaidId = ResolveRaidId;
	}
	Profile.Checkpoint.ActiveRaidId = Profile.ActiveRaidId;
	Profile.Checkpoint.ResolvedRaidId = Profile.ResolvedRaidId;
	Profile.CheckpointInventoryRevision = Inventory->GetRevision();
	Profile.bCheckpointSaved = false;
	Profile.LastSaveError.Reset();
	OutCheckpoint = Profile.Checkpoint;
	return true;
}

bool UPDSessionProfileSubsystem::CreateRaidStartCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
	const FGuid& RaidId, FPDProfileCheckpoint& OutCheckpoint, FString& OutError)
{
	if (!RaidId.IsValid())
	{
		OutError = TEXT("유효한 출격 식별자가 필요합니다.");
		return false;
	}
	return CreateCheckpointInternal(ParticipantId, Inventory, OutCheckpoint, OutError, false, RaidId);
}

bool UPDSessionProfileSubsystem::CreateRaidResultCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
	const FGuid& RaidId, FPDProfileCheckpoint& OutCheckpoint, FString& OutError)
{
	if (!RaidId.IsValid())
	{
		OutError = TEXT("확정할 출격 식별자가 필요합니다.");
		return false;
	}
	return CreateCheckpointInternal(ParticipantId, Inventory, OutCheckpoint, OutError, true, FGuid(), RaidId);
}

bool UPDSessionProfileSubsystem::BuildRaidResultPresentation(const FString& ParticipantId, const FGuid& RaidId,
	const FName RegionId, const bool bExtracted, const bool bPartyResolved, const EPDRaidResultEndReason EndReason, const double RaidStartedServerTime,
	const double ResultServerTime, const FPDPersonalItemSnapshot& BeforeResolutionItems,
	const FPDPersonalItemSnapshot& FinalItems, FPDRaidResultPresentation& OutResult, FString& OutError) const
{
	OutResult = FPDRaidResultPresentation();
	OutError.Reset();
	const FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	if (!Profile || !RaidId.IsValid() || Profile->RaidStartSnapshotId != RaidId || !Profile->bHasRaidStartSnapshot
		|| !IsWithinTransportLimits(Profile->RaidStartItems) || !IsWithinTransportLimits(BeforeResolutionItems)
		|| !IsWithinTransportLimits(FinalItems))
	{
		OutError = TEXT("이번 레이드의 시작·확정 물품 자료가 준비되지 않았습니다.");
		return false;
	}
	const bool bValidEndReason = bExtracted
		? EndReason == EPDRaidResultEndReason::SafeExtraction
		: EndReason == EPDRaidResultEndReason::Death || EndReason == EPDRaidResultEndReason::ConnectionClosed;
	if (!bValidEndReason)
	{
		OutError = TEXT("레이드 결과와 종료 사유가 일치하지 않습니다.");
		return false;
	}

	OutResult.RaidId = RaidId;
	OutResult.RegionId = RegionId;
	OutResult.bExtracted = bExtracted;
	OutResult.EndReason = EndReason;
	OutResult.bPartyResolved = bPartyResolved;
	OutResult.SurvivalSeconds = RaidStartedServerTime > 0.0 && ResultServerTime >= RaidStartedServerTime
		? static_cast<float>(ResultServerTime - RaidStartedServerTime) : 0.0f;

	TArray<FPDItemInstance> StartItems;
	TArray<FPDItemInstance> BeforeResolution;
	TArray<FPDItemInstance> Final;
	PDSessionProfiles::AppendSnapshotItems(Profile->RaidStartItems, StartItems);
	PDSessionProfiles::AppendSnapshotItems(BeforeResolutionItems, BeforeResolution);
	PDSessionProfiles::AppendSnapshotItems(FinalItems, Final);
	for (const FPDItemInstance& Item : Final) { OutResult.FinalItems.Add(PDSessionProfiles::MakeResultItem(Item)); }
	TArray<FPDItemInstance> Returned;
	PDSessionProfiles::AppendSnapshotItems(FinalItems, Returned, false);
	for (const FPDItemInstance& Item : Returned) { OutResult.ReturnedItems.Add(PDSessionProfiles::MakeResultItem(Item)); }
	OutResult.ReturnedItemCount = PDSessionProfiles::SumQuantity(OutResult.ReturnedItems);
	/** 시작→결과 직전 비교에서는 얻은 물품만 표시한다. 소비·사용은 손실 화면의 대상이 아니다. */
	TArray<FPDRaidResultItem> ConsumedDuringRaid;
	PDSessionProfiles::BuildItemDelta(StartItems, BeforeResolution, OutResult.AcquiredItems, ConsumedDuringRaid);
	/** 결과 직전→실제 보존 상태 비교에서만 실패·손실 목록을 만든다. */
	TArray<FPDRaidResultItem> ResolutionGains;
	PDSessionProfiles::BuildItemDelta(BeforeResolution, Final, ResolutionGains, OutResult.LostItems);
	OutResult.FinalItemCount = PDSessionProfiles::SumQuantity(OutResult.FinalItems);
	OutResult.AcquiredItemCount = PDSessionProfiles::SumQuantity(OutResult.AcquiredItems);
	OutResult.LostItemCount = PDSessionProfiles::SumQuantity(OutResult.LostItems);
	return true;
}

bool UPDSessionProfileSubsystem::IsRaidStartSaved(const FString& ParticipantId, const UPDInventoryComponent* Inventory, const FGuid& RaidId) const
{
	const FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	return RaidId.IsValid() && Profile && PDSessionProfiles::IsServerInventory(Inventory)
		&& Profile->ActiveRaidId == RaidId && Profile->Checkpoint.ActiveRaidId == RaidId
		&& Profile->Checkpoint.NPCProgress.Revision == Profile->RuntimeNPCProgress.Revision
		&& Profile->bCheckpointSaved && Profile->CheckpointInventoryRevision == Inventory->GetRevision();
}

bool UPDSessionProfileSubsystem::AcknowledgeCheckpoint(const FString& ParticipantId, const FGuid& ResultId, bool bSuccess, int64 ClientRevision, const FString& Error)
{
	FPDSessionPlayerProfile* Profile = Profiles.Find(ParticipantId);
	if (!Profile || !ResultId.IsValid() || Profile->Checkpoint.ResultId != ResultId)
	{
		return false;
	}
	if (Profile->bCheckpointSaved)
	{
		return bSuccess && ClientRevision == Profile->LastSavedClientRevision;
	}
	if (bSuccess && ClientRevision <= Profile->LastSavedClientRevision)
	{
		return false;
	}
	Profile->bCheckpointSaved = bSuccess;
	Profile->LastSaveError = bSuccess ? FString() : Error.Left(256);
	if (bSuccess)
	{
		Profile->LastSavedClientRevision = ClientRevision;
	}
	return true;
}
