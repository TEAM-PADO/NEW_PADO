#pragma once
#include "CoreMinimal.h"
#include "UI/NPC/Quest/PDQuestOperation.h"
#include "PDQuestRequest.generated.h"

USTRUCT(BlueprintType)
struct PADO_API FPDQuestRequest
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGuid RequestId;
	UPROPERTY(BlueprintReadOnly) FName QuestId;
	UPROPERTY(BlueprintReadOnly) int64 Revision = 0;
	UPROPERTY(BlueprintReadOnly) EPDQuestOperation Operation = EPDQuestOperation::Accept;
};
