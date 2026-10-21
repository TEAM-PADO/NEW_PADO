#pragma once
#include "CoreMinimal.h"
#include "NPC/Service/Enum/PDServiceQuestState.h"
#include "PDServiceQuestRequirement.generated.h"

/** One `A` or `A:Accepted` token of a quest prerequisite. */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceQuestRequirement
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName QuestId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EPDServiceQuestState State = EPDServiceQuestState::Completed;
};
