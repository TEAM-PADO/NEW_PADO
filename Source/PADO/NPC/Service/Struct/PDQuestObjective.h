#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "PDQuestObjective.generated.h"

class AActor;

UENUM(BlueprintType)
enum class EPDQuestObjectiveType : uint8 { Visit, Kill, Extract, Interact };

inline bool PDQuestUsesDistinctTargets(EPDQuestObjectiveType Type)
{
	return Type == EPDQuestObjectiveType::Visit || Type == EPDQuestObjectiveType::Interact;
}

/** Stable objective IDs belong to the quest, independently of display order. Materials remain separate. */
USTRUCT(BlueprintType)
struct PADO_API FPDQuestObjective
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EPDQuestObjectiveType Type = EPDQuestObjectiveType::Visit;
	/** IDs in DT_QuestTargets. Visits and interactions count distinct targets. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FName> Targets;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 Count = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FName> RequiresObjectives;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bSameRaid = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bPersistOnFailure = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bAllowPriorCompletion = false;
};

/** Registry validates authored IDs and maps kills to real classes and visits to explicit actors/exit IDs. */
USTRUCT(BlueprintType)
struct PADO_API FPDQuestTargetData : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EPDQuestObjectiveType Type = EPDQuestObjectiveType::Visit;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName RegionId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<AActor> ActorClass;
	/** Kill only the placed enemy whose QuestTargetId is this row ID, not every enemy of ActorClass. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bPlacedActorOnly = false;
	/** Visits from an existing extraction box use its saved ExitId; a visit actor uses the row ID. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ExtractionId;
};

USTRUCT(BlueprintType)
struct PADO_API FPDQuestObjectiveProgress
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName QuestId;
	UPROPERTY(BlueprintReadOnly) FName ObjectiveId;
	UPROPERTY(BlueprintReadOnly) int32 Count = 0;
	UPROPERTY(BlueprintReadOnly) TArray<FName> VisitedTargets;
	UPROPERTY(BlueprintReadOnly) FGuid RaidId;
	bool operator==(const FPDQuestObjectiveProgress& Other) const
	{
		return QuestId==Other.QuestId && ObjectiveId==Other.ObjectiveId && Count==Other.Count
			&& VisitedTargets==Other.VisitedTargets && RaidId==Other.RaidId;
	}
};

/** Only server-observed events since feature introduction; no inferred historic kills. */
USTRUCT(BlueprintType)
struct PADO_API FPDQuestEventHistory
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) EPDQuestObjectiveType Type = EPDQuestObjectiveType::Visit;
	UPROPERTY(BlueprintReadOnly) FName TargetId;
	UPROPERTY(BlueprintReadOnly) int32 Count = 0;
	bool operator==(const FPDQuestEventHistory& Other) const { return Type==Other.Type && TargetId==Other.TargetId && Count==Other.Count; }
};
