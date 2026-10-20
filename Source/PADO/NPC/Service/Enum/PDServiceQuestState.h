#pragma once
#include "CoreMinimal.h"
#include "PDServiceQuestState.generated.h"

/** Quest state a prerequisite asks for. PM `Quests.csv` `Prerequisite`: `A` means `A:Completed`. */
UENUM(BlueprintType)
enum class EPDServiceQuestState : uint8
{
	/** Completed */
	Completed,
	/** Accepted or completed (`A:Accepted`) */
	Accepted
};
