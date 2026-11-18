#pragma once
#include "UI/ViewModel/PDViewModelBase.h"
#include "UI/Journal/PDJournalTypes.h"
#include "NPC/Service/Struct/PDServiceResult.h"
#include "PDJournalViewModel.generated.h"

class UPDServiceComponent;
class UPDInventoryComponent;
class UPDServiceRequestSubsystem;
class UDataTable;
DECLARE_MULTICAST_DELEGATE(FPDJournalChanged);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDQuestFeedbackRaised, const FPDQuestFeedback&);

/** Read-only projection of existing saved quest progress. Never grants, accepts or saves anything. */
UCLASS()
class PADO_API UPDJournalViewModel : public UPDViewModelBase
{
	GENERATED_BODY()
public:
	void Refresh();
	void ObserveIntent(EPDServiceType Type, FName QuestId);
	UFUNCTION(BlueprintPure) TArray<FPDJournalEntry> GetCompletedEntries() const { return CompletedEntries; }
	TArray<FPDJournalEntry> GetActiveEntries() const;
	FName GetShortcutQuest() const;
	void DismissShortcut() { ShortcutUntil=0; ShortcutQuest=NAME_None; }
	bool GetEntry(FName Id, FPDJournalEntry& Out) const;
	FPDJournalChanged OnJournalChanged;
	FPDQuestFeedbackRaised OnFeedback;
	/** Pure conversion also used by regression tests; order is deterministic, never a guessed completion date. */
	static TArray<FPDJournalEntry> BuildCompleted(const struct FPDServiceRuntimeState& State, const UDataTable* Table, const class UPDItemCatalog* Catalog);
protected:
	virtual void OnViewModelInitialized() override;
	virtual void OnViewModelDeinitialized() override;
	virtual void OnPlayerControllerChanged(APlayerController* Controller) override;
	virtual void OnWorldChanged() override;
private:
	friend class FPDJournalFeedbackGuardTest;
	void BindSources();
	void UnbindSources();
	UFUNCTION() void InventoryChanged();
	UFUNCTION() void RequestCompleted(const FPDServiceResult& Result);
	void DeliverResult();
	static bool MakeEntry(FName Id, const UDataTable* Table, const class UPDItemCatalog* Catalog, bool bCompleted, FPDJournalEntry& Out);
	TWeakObjectPtr<APlayerController> BoundController;
	TWeakObjectPtr<UPDServiceComponent> Service;
	TWeakObjectPtr<UPDInventoryComponent> Inventory;
	TWeakObjectPtr<UPDServiceRequestSubsystem> Requests;
	FDelegateHandle RuntimeHandle;
	UPROPERTY(Transient) TArray<FPDJournalEntry> CompletedEntries;
	TMap<FName,int32> GoalCounts;
	int32 ProfileRestoreRevision = INDEX_NONE;
	TSet<int64> DeliveredRequests;
	EPDServiceType IntentType = EPDServiceType::None;
	FName IntentQuest;
	FPDServiceResult AwaitingResult;
	bool bAwaitingResult = false;
	int64 JournalRevision = INDEX_NONE;
	int32 BagRevision = INDEX_NONE;
	FName ShortcutQuest;
	double ShortcutUntil = 0;
};
