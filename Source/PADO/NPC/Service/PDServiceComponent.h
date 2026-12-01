// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "NPC/Service/PDServiceTransport.h"
#include "NPC/Service/Struct/PDServiceResult.h"
#include "NPC/Service/Struct/PDServiceRuntimeState.h"
#include "NPC/Service/Struct/PDServiceItemData.h"
#include "NPC/Service/Struct/PDServiceCommittedSnapshot.h"
#include "NPC/Service/Struct/PDServiceRestoreResult.h"
#include "NPC/Service/Struct/PDServiceSaveNotification.h"
#include "PDServiceComponent.generated.h"

DECLARE_MULTICAST_DELEGATE(FPDServiceRuntimeChanged);
/** Server-local hand-off of a committed value copy to core. Not a file-save event. */
DECLARE_MULTICAST_DELEGATE_OneParam(FPDServiceProgressCommitted, const FPDServiceCommittedSnapshot&);
class UPDServiceComponent;
class APDServiceNPC;
class APDRaidGameState;
struct FPDQuestEvaluation;
struct FPDServiceQuestItem;
enum class EPDQuestBlockReason : uint8;
/** Server-local: HasUnlockedRegion answers may have changed for this player. Re-query; no added/removed list. */
DECLARE_MULTICAST_DELEGATE_OneParam(FPDServiceRegionUnlocksChanged, UPDServiceComponent&);

/** Owning-player NPC service endpoint. Persistence follows contract v1; core connects the save path later. */
UCLASS()
class PADO_API UPDServiceComponent : public UActorComponent, public IPDServiceTransport
{
	GENERATED_BODY()
public:
	UPDServiceComponent();
	virtual bool SendServiceRequest(const FPDServiceRequest& Request) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	const FPDServiceRuntimeState& GetRuntimeState() const { return RuntimeState; }
	const UDataTable* GetServiceItems() const;
	bool IsServiceItemUnlocked(const FPDServiceItemData& Item) const;
	bool IsQuestInProgress(FName QuestId) const;
	const UDataTable* GetServiceQuests() const { return ServiceQuests.LoadSynchronous(); }
	const UDataTable* GetServiceResearch() const { return ServiceResearch.LoadSynchronous(); }
	const UDataTable* GetQuestTargets() const { return QuestTargets.LoadSynchronous(); }
	int32 GetObjectiveCount(FName QuestId, FName ObjectiveId) const;
	bool AreQuestGoalsMet(FName QuestId) const;
	FPDQuestEvaluation EvaluateQuest(FName QuestId) const;
	/** Shared interaction gate used by submission, server transport and presentation invalidation. */
	EPDQuestBlockReason GetServiceAvailability(FName NpcId) const;
	const APDServiceNPC* FindInventorySaleVendor() const;
	/** Server-only entry points; no client RPC or UI owns objective progress. */
	void BeginQuestRaid(const FGuid& RaidId);
	void ResolveQuestRaid(const FGuid& RaidId, bool bExtracted, FName RegionId);
	void RecordQuestVisit(FName TargetId, const FGuid& RaidId);
	/** Only the owner of a field action can record it after validating and applying the interaction. */
	void RecordQuestInteraction(FName TargetId, const FGuid& RaidId);
	/** Pass the killer's participating raid to share eligible elite targets with teammates. */
	void RecordQuestKill(const AActor& Enemy, const FGuid& RaidId, const FGuid& EventId, const APDRaidGameState* KillerRaid = nullptr);
	void RefreshQuestGoals(bool bCommit = true);
	/** Any `|` group whose requirements are all met. Unknown quest IDs and empty groups are never met. */
	bool HasQuestPrerequisite(const struct FPDServiceQuestData& Quest) const;
	/** Accepted is met by an accepted or completed quest. */
	bool IsQuestRequirementMet(const struct FPDServiceQuestRequirement& Requirement) const;
	FPDServiceRuntimeChanged OnRuntimeChanged;

	// ── Region unlocks (server; core judges raid entry per participant, see UI 문서 §15 / 코어 문서 4절) ──

	/** This player's own unlock. The starting region is never listed; core always allows it.
	 *  False while a bound restore has not completed, so core re-checks after OnUnlockedRegionsChanged. */
	bool HasUnlockedRegion(FName RegionId) const;
	/** Quests whose completion unlocks RegionId (quest table `UnlockRegions`), for "missing quest" texts. */
	void FindQuestsUnlockingRegion(FName RegionId, TArray<FName>& OutQuestIds) const;
	/** Service component on the controller owning PlayerState. Null without a controller (e.g. still joining). */
	static UPDServiceComponent* Find(const class APlayerState* PlayerState);
	/** Fired on the server after quest completion or restore Begin/Complete/Abort changed HasUnlockedRegion answers. */
	FPDServiceRegionUnlocksChanged OnUnlockedRegionsChanged;

	// ── Persistence contract v1 (server only; core drives the calls, see Docs/NPC 저장 연동 헤더안.md) ──
	// Until core calls Begin once, services keep the session-only behaviour. After Begin, state-changing
	// services stay blocked until Complete succeeds.

	/** Binds the session/profile and closes the service gate. Keeps RequestContextId for the same session/profile. */
	FPDServiceRestoreResult BeginProgressRestore(const FPDServicePersistenceContext& Context);
	/** Validates a value copy without changing runtime state. */
	FPDServiceRestoreResult PrepareProgressRestore(const FPDServicePersistenceContext& Context, const FPDServiceProgressData& Progress);
	/** Applies only the copy validated by Prepare. No costs, rewards, revision bump or commit notification. */
	FPDServiceRestoreResult ApplyPreparedProgressRestore(const FPDServicePersistenceContext& Context, const FGuid& PreparationId);
	/** Opens the service gate. Requires an applied copy and a bound OnProgressCommitted subscriber. */
	FPDServiceRestoreResult CompleteProgressRestore(const FPDServicePersistenceContext& Context, const FGuid& PreparationId);
	/** Drops a prepared copy and keeps services blocked. Does not roll back items. */
	void AbortProgressRestore(const FPDServicePersistenceContext& Context);
	bool IsProgressRestored() const { return bProgressRestored; }
	/** Restored runtime progress as a value copy. False before Complete or off authority. */
	bool TryMakeProgressSnapshot(FPDServiceProgressData& OutProgress) const;
	const FPDServicePersistenceContext& GetPersistenceContext() const { return BoundContext; }

	/** Fired once per state-changing successful request, after the result is cached and before the request guard ends. */
	FPDServiceProgressCommitted OnProgressCommitted;

	/** Core accepted a committed copy into session state. False means ignored (context/order mismatch), not a failed trade. */
	bool NotifyCheckpointAccepted(const FPDServiceCheckpointReceipt& Receipt);
	/** File-save state for an accepted receipt. Late notifications of finished attempts are ignored. */
	bool NotifyFileSaveState(const FPDServiceSaveNotification& Notification);
	/** Latest file-save state recorded for an accepted request, or null. */
	const FPDServiceSaveNotification* FindSaveNotification(int64 NpcRequestId) const;

#if !UE_BUILD_SHIPPING
	/** Local authority only, for testing until profile restore/quest rewards are connected. */
	bool SetDebugRuntimeState(int64 Money, FGameplayTag UnlockItem = FGameplayTag());
	/** Debug stand-in for core (`PD.Service.FakeCore`): restores the current progress and accepts every committed copy. */
	bool SetDebugFakeCore(bool bEnable);
	/** Debug file-save state for the newest receipt. Pending starts a new attempt; Saved/Failed finish the active one. */
	bool SendDebugFileSaveState(EPDServiceFileSaveState State);

	/** `PD.Quest.*` 개발 명령용 목표 상태입니다. */
	enum class EDebugQuestState : uint8 { Accepted, GoalCompleted, Completed };
	/** 호스트 권한에서 의뢰 하나를 강제로 해당 상태로 둡니다. 완료 시 해금은 항상, 돈·보상 아이템은 bGrantRewards일 때만 지급합니다. */
	bool DebugSetQuestState(FName QuestId, EDebugQuestState State, bool bGrantRewards, FString& OutMessage);
	/** 선행 의뢰를(첫 OR 조합 우선) 모두 완료하고 대상 의뢰를 State로 둡니다. 건너뛴 의뢰의 수락 아이템·보상은 주지 않습니다. */
	bool DebugJumpToQuest(FName QuestId, EDebugQuestState State, FString& OutMessage);
	/** 의뢰 기록을 지웁니다. None이면 전체 의뢰 기록·이벤트 기록을 지우고 해금도 다시 계산합니다. */
	bool DebugResetQuest(FName QuestId, FString& OutMessage);
	/** 의뢰가 주는 해금만 완료 기록 기준으로 다시 맞춥니다. 의뢰와 무관한 해금은 그대로 둡니다. */
	bool DebugRecalcQuestUnlocks(FString& OutMessage);
	/** 의뢰별 상태·선행 조건을 로그 줄로 만듭니다. */
	void DebugDescribeQuests(const FString& Filter, TArray<FString>& OutLines) const;
#endif

private:
	friend class FPDServiceServerBoundaryTest;
	friend class FPDServiceEconomyTest;
	friend class FPDServiceProgressTest;
	friend class FPDAIKillCountTest;
	friend class FPDQuestWorldCompletionTest;
	friend class FPDServicePersistenceTest;
	friend class FPDNPCProgressPageTest;
	friend class FPDServiceSaveStateTest;
	friend class FPDServiceQuestDebugTest;
	friend struct FPDResearchTestAccess;
	static constexpr int32 ResultCacheCapacity = 64;
	static constexpr int32 ReceiptCapacity = 128;

	enum class ERestorePhase : uint8 { None, Begun, Prepared, Applied, Completed };

	struct FReceiptRecord
	{
		FPDServiceCheckpointReceipt Receipt;
		FPDServiceSaveNotification Latest;
		TArray<int64> FinishedAttempts;
	};

	EPDServiceRestoreCode CheckContext(const FPDServicePersistenceContext& Context) const;
	EPDServiceRestoreCode ValidateProgress(const FPDServiceProgressData& Progress, FString& OutError) const;
	FPDServiceProgressData MakeProgressData() const;
	bool AllowsServiceByPersistence() const { return !bPersistenceBound || bProgressRestored; }
	EPDQuestBlockReason GetServiceAvailability(FName NpcId, const APDServiceNPC* NPC) const;
	/** Regions HasUnlockedRegion answers true for. */
	TArray<FName> GetEffectiveUnlockedRegions() const;
	/** Broadcasts OnUnlockedRegionsChanged when the effective set differs from Before (order ignored). */
	void NotifyRegionUnlocksIfChanged(const TArray<FName>& Before);
	/** Captures the committed copy while inventory callbacks have not run yet. No-op without subscribers. */
	void CaptureCommit(const FPDServiceRequest& Request, const class UPDInventoryComponent* Inventory);
	/** Sends an accepted save state to the owning player's UI. The diagnostic Error stays on the server. */
	void SendSaveStateToOwner(const FPDServiceSaveNotification& Notification);

	bool bPersistenceBound = false;
	bool bProgressRestored = false;
	/** A restore completed for the bound session/profile; later restores may not roll back to an older revision. */
	bool bHasRestoredProgress = false;
	ERestorePhase RestorePhase = ERestorePhase::None;
	FPDServicePersistenceContext BoundContext;
	FGuid PreparationId;
	FPDServiceProgressData PreparedProgress;
	TOptional<FPDServiceCommittedSnapshot> PendingCommit;
	TArray<FReceiptRecord> Receipts;
#if !UE_BUILD_SHIPPING
	FDelegateHandle DebugCoreHandle;
	int64 DebugSaveAttempt = 0;
	bool CanApplyDebugQuestChange(FString& OutMessage) const;
	/** 수정 후 목표 갱신·저장 경로(CommitQuestProgress)·지역 해금 알림을 한 번에 처리합니다. */
	void FinishDebugQuestChange(const TArray<FName>& RegionsBefore, FString& OutMessage);
	/** RuntimeState만 바꿉니다. 아이템 지급은 OutGrants에 모읍니다. */
	bool ApplyDebugQuestState(FName QuestId, EDebugQuestState State, bool bGrantAcceptItems, bool bGrantRewards,
		TArray<FPDServiceQuestItem>& OutGrants, int64& OutMoney, FString& OutMessage);
	bool CollectDebugJumpChain(FName QuestId, TArray<TPair<FName, EDebugQuestState>>& InOutSteps, TSet<FName>& Visiting, FString& OutMessage) const;
#endif
	UFUNCTION(Server, Reliable)
	void ServerServiceRequest(const FPDServiceRequest& Request);
	UFUNCTION(Client, Reliable)
	void ClientServiceResult(const FPDServiceResult& Result);
	/** Separate from ClientServiceResult: a finished trade is never re-sent for a save update. */
	UFUNCTION(Client, Reliable)
	void ClientServiceSaveState(const FPDServiceSaveNotification& Notification);

	FPDServiceResult HandleRequest(const FPDServiceRequest& Request);
	FPDServiceResult ValidateAndPlan(const FPDServiceRequest& Request);
	FPDServiceResult ExecuteEconomy(const FPDServiceRequest& Request, const class APDServiceNPC& NPC);
	FPDServiceResult ExecuteProgress(const FPDServiceRequest& Request, const class APDServiceNPC& NPC);
	static bool SupportsRequest(const FPDServiceRequest& Request, const struct FPDNPCData& Data);

	// Controller lifetime, not NPC-window lifetime. Never reset when a window closes.
	int64 HighestRequestId = 0;
	TArray<FPDServiceResult> RecentResults;
	bool bExecuting = false;
	UPROPERTY(ReplicatedUsing = OnRep_RuntimeState)
	FPDServiceRuntimeState RuntimeState;
	void RecordQuestEvent(EPDQuestObjectiveType Type, FName TargetId, const FGuid& RaidId, const FGuid& EventId);
	void CommitQuestProgress();
	void BindQuestInventory();
	UFUNCTION() void HandleQuestInventoryChanged();
	TWeakObjectPtr<class UPDInventoryComponent> ObjectiveInventory;
	UPROPERTY(EditDefaultsOnly, Category="PADO|NPC")
	TSoftObjectPtr<UDataTable> QuestTargets = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/PADO/NPC/DT_QuestTargets.DT_QuestTargets")));
	UFUNCTION() void OnRep_RuntimeState();
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC")
	TSoftObjectPtr<UDataTable> ServiceItems = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/PADO/NPC/DT_ServiceItems.DT_ServiceItems")));
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC")
	TSoftObjectPtr<UDataTable> ServiceQuests = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/PADO/NPC/DT_ServiceQuests.DT_ServiceQuests")));
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC")
	TSoftObjectPtr<UDataTable> ServiceResearch = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/PADO/NPC/DT_ServiceResearch.DT_ServiceResearch")));
};
