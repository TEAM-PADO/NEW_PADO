#pragma once
#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "NPC/Service/Struct/PDServiceResearchLevel.h"
#include "NPC/Service/Struct/PDQuestObjective.h"
#include "PDServiceRuntimeState.generated.h"

/** Session-only state. Persistence/profile restoration is intentionally not implied. */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceRuntimeState
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly) int64 Money = 0;
	UPROPERTY(BlueprintReadOnly) FGameplayTagContainer UnlockedItems;
	UPROPERTY(BlueprintReadOnly) int64 Revision = 0;
	UPROPERTY(BlueprintReadOnly) TArray<FName> AcceptedQuests;
	UPROPERTY(BlueprintReadOnly) TArray<FName> CompletedQuests;
	UPROPERTY(BlueprintReadOnly) TArray<FName> GoalCompletedQuests;
	UPROPERTY(BlueprintReadOnly) TArray<FPDQuestObjectiveProgress> QuestObjectives;
	UPROPERTY(BlueprintReadOnly) TArray<FPDQuestEventHistory> QuestHistory;
	UPROPERTY(BlueprintReadOnly) FGuid QuestRaidId;
	UPROPERTY(BlueprintReadOnly) FGuid ResolvedQuestRaidId;
	UPROPERTY(BlueprintReadOnly) TArray<FGuid> ProcessedQuestEvents;
	UPROPERTY(BlueprintReadOnly) TArray<FName> UnlockedServices;
	UPROPERTY(BlueprintReadOnly) TArray<FName> UnlockedRegions;
	/** Array rather than a replicated TMap. IDs remain unique through SetResearchLevel. */
	UPROPERTY(BlueprintReadOnly) TArray<FPDServiceResearchLevel> ResearchLevels;
	int32 GetResearchLevel(FName Id) const
	{
		const FPDServiceResearchLevel* Entry = ResearchLevels.FindByPredicate([Id](const FPDServiceResearchLevel& Value) { return Value.ResearchId == Id; });
		return Entry ? Entry->Level : 0;
	}
	void SetResearchLevel(FName Id, int32 Level)
	{
		FPDServiceResearchLevel* Entry = ResearchLevels.FindByPredicate([Id](const FPDServiceResearchLevel& Value) { return Value.ResearchId == Id; });
		if (!Entry) { Entry = &ResearchLevels.AddDefaulted_GetRef(); Entry->ResearchId = Id; }
		Entry->Level = Level;
	}
};
