#pragma once
#include "CoreMinimal.h"
#include "NPC/Service/Struct/PDServiceQuestRequirement.h"
#include "PDServiceQuestPrerequisite.generated.h"

/** One `&` group of a quest prerequisite: every requirement must be met. An empty group is never met. */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceQuestPrerequisite
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FPDServiceQuestRequirement> AllOf;
};
