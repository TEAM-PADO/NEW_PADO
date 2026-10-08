#pragma once
#include "CoreMinimal.h"
#include "PDQuestOperation.generated.h"

UENUM(BlueprintType)
enum class EPDQuestOperation : uint8
{
	Accept,
	Submit
};
