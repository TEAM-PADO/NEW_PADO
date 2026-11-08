#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "PDMapQuestPage.generated.h"

class UPDMapScreenWidget;
class UPDServiceComponent;
class UDataTable;
struct FPDServiceRuntimeState;

struct FPDMapQuestEntry
{
	FText Title;
	TArray<FText> Objectives;
};

/** Populates the authored quest list while its tab is open. */
UCLASS()
class UPDMapQuestPage : public UObject
{
	GENERATED_BODY()

public:
	void Open();
	void Close();
	void ResetScroll();
	void Scroll(float WheelDelta);

private:
	friend class FPDMapQuestTabsTest;
	UPDMapScreenWidget& Screen() const;
	void RefreshQuests();
	void RefreshQuestView();
	static TArray<FPDMapQuestEntry> BuildQuestEntries(const FPDServiceRuntimeState& State, const UDataTable* Table);
	TWeakObjectPtr<UPDServiceComponent> QuestService;
	FDelegateHandle RuntimeChangedHandle;
	TArray<FPDMapQuestEntry> QuestEntries;
	int64 QuestRevision = INDEX_NONE;
	bool bQuestsAvailable = false;
};
