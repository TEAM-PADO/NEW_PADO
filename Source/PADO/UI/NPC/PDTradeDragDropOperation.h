#pragma once

#include "CoreMinimal.h"
#include "Blueprint/DragDropOperation.h"
#include "PDTradeDragDropOperation.generated.h"

/** Inventory creates this operation; the trade UI validates against its supplied owned stacks. */
UCLASS(BlueprintType, Blueprintable)
class PADO_API UPDTradeDragDropOperation : public UDragDropOperation
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ExposeOnSpawn = "true")) FName StackId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ExposeOnSpawn = "true", ClampMin = "1")) int32 Quantity = 1;
};
