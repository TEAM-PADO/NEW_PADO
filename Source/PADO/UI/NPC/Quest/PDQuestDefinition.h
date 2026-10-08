#pragma once
#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "PDQuestDefinition.generated.h"

class UTexture2D;

/** Fixed quest authoring data. Player progress never lives in this table. */
USTRUCT(BlueprintType)
struct PADO_API FPDQuestDefinition : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName QuestId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Title;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TSoftObjectPtr<UTexture2D> Image;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName RequiredItemId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText RequiredItemName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="1")) int32 RequiredQuantity = 5;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName RewardItemId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText RewardItemName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="1")) int32 RewardQuantity = 12;
};
