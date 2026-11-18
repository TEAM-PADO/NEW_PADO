#pragma once
#include "CoreMinimal.h"
#include "NPC/Service/Struct/PDServiceQuestItem.h"
#include "NPC/Service/PDQuestEvaluation.h"
#include "PDJournalTypes.generated.h"

/** Presentation records have a section ID so later record types can reuse the same browser. */
USTRUCT(BlueprintType)
struct PADO_API FPDJournalEntry
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName Section = TEXT("Quests");
	UPROPERTY(BlueprintReadOnly) FName Id;
	UPROPERTY(BlueprintReadOnly) FName NpcId;
	UPROPERTY(BlueprintReadOnly) FText Title;
	UPROPERTY(BlueprintReadOnly) FText Giver;
	UPROPERTY(BlueprintReadOnly) FText Story;
	UPROPERTY(BlueprintReadOnly) TSoftObjectPtr<class UTexture2D> Artwork;
	UPROPERTY(BlueprintReadOnly) FName RegionId;
	UPROPERTY(BlueprintReadOnly) int64 RewardMoney = 0;
	UPROPERTY(BlueprintReadOnly) TArray<int32> RequiredCounts;
	UPROPERTY(BlueprintReadOnly) bool bGoalsMet = false;
	UPROPERTY(BlueprintReadOnly) TArray<FText> Objectives;
	UPROPERTY(BlueprintReadOnly) TArray<FPDServiceQuestItem> Materials;
	UPROPERTY(BlueprintReadOnly) TArray<int32> Counts;
	UPROPERTY(BlueprintReadOnly) TArray<FPDServiceQuestItem> Rewards;
	UPROPERTY(BlueprintReadOnly) TArray<FName> UnlockItems;
	UPROPERTY(BlueprintReadOnly) bool bCompleted = false;
	/** Local read model, derived from authority-owned sources; never persisted or replicated. */
	FPDQuestEvaluation Evaluation;
};

UENUM()
enum class EPDQuestFeedbackKind : uint8 { Accepted, Completed, Progress };

USTRUCT()
struct PADO_API FPDQuestFeedback
{
	GENERATED_BODY()
	UPROPERTY() EPDQuestFeedbackKind Kind = EPDQuestFeedbackKind::Accepted;
	UPROPERTY() FPDJournalEntry Entry;
	UPROPERTY() FName ObjectiveItem;
	UPROPERTY() FText Objective;
	UPROPERTY() int32 Count = 0;
	UPROPERTY() int32 Required = 0;
	bool bMaterialObjective = true;
};
