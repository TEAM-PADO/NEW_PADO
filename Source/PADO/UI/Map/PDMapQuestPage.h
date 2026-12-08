#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "NPC/Service/PDQuestEvaluation.h"
#include "PDMapQuestPage.generated.h"

class UPDMapScreenWidget;
class UPDServiceComponent;
class UDataTable;
class UPDInventoryComponent;
class UBorder;
struct FPDServiceRuntimeState;

struct FPDMapQuestObjective
{
	FText Description;
	int32 Required=0;
	int32 BagCount=0;
	bool bHasBagCount=false;
};

struct FPDMapQuestEntry
{
	FName Id;
	FText Title;
	TArray<FText> Objectives;
	TArray<FPDMapQuestObjective> Details;
	FPDQuestEvaluation Evaluation;
	/** DT_QuestTargets rows of objectives still in progress. The map circles the zones that hold them. */
	TArray<FName> ActiveTargets;
};

/** Read-only quest/bag presentation. Expansion is local UI state. */
UCLASS()
class UPDMapQuestPage : public UObject
{
	GENERATED_BODY()

public:
	void Open();
	void Close();
	void ResetScroll();
	void Scroll(float WheelDelta);
	void RefreshSources();
	const TArray<FPDMapQuestEntry>& GetQuestEntries() const { return QuestEntries; }

private:
	friend class FPDMapQuestTabsTest;
	friend class FPDQuestProjectionParityTest;
	UPDMapScreenWidget& Screen() const;
	void RefreshQuests();
	void RefreshQuestView();
	void ToggleExpansion(FName Id);
	void ApplyExpansion();
	UFUNCTION() void HandleInventoryChanged();
	static TArray<FPDMapQuestEntry> BuildQuestEntries(const FPDServiceRuntimeState& State, const UDataTable* Table,
		const UPDInventoryComponent* Inventory=nullptr, const UPDServiceComponent* Service=nullptr);
	TWeakObjectPtr<UPDServiceComponent> QuestService;
	TWeakObjectPtr<UPDInventoryComponent> BagInventory;
	FDelegateHandle RuntimeChangedHandle;
	TArray<FPDMapQuestEntry> QuestEntries;
	TSet<FName> ExpandedQuests;
	TMap<FName,TWeakObjectPtr<UBorder>> RenderedRows;
	int64 QuestRevision = INDEX_NONE;
	int32 InventoryRevision=INDEX_NONE;
	bool bInventoryReady=false;
	bool bOpen=false;
	bool bInitialExpansion=false;
	bool bQuestsAvailable = false;
	EPDQuestBlockReason ContextAvailability = EPDQuestBlockReason::UnknownQuest;
	TWeakObjectPtr<AActor> ObservedVendor;
};
