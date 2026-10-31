#pragma once

#include "CoreMinimal.h"
#include "Blueprint/DragDropOperation.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "UI/NPC/Enum/PDTradeDragSource.h"
#include "PDTradeDragDropOperation.generated.h"

class UPDTradeInventoryViewModel;

/** Inventory creates this operation; the trade UI validates against its supplied owned stacks. */
UCLASS(BlueprintType, Blueprintable)
class PADO_API UPDTradeDragDropOperation : public UDragDropOperation
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ExposeOnSpawn = "true")) FName StackId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ExposeOnSpawn = "true", ClampMin = "1")) int32 Quantity = 1;
	/** 끈 곳이다. 판매 칸에서 끈 것을 가방·창고에 놓으면 판매 목록에서 빼고, 다른 판매 칸에 놓으면 자리를 옮긴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ExposeOnSpawn = "true")) EPDTradeDragSource Source = EPDTradeDragSource::Inventory;
	/** 가방·창고에서 끈 아이템의 실제 칸과 값이다(놓은 칸으로 옮기는 명령에 쓴다). 판매 칸에서 끈 것은 비어 있다. */
	UPROPERTY(BlueprintReadOnly) int32 SourceSlot = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly) FPDItemInstance Item;
	/** Source identity and view lifetime are checked before accepting an owned-item drop. */
	UPROPERTY(Transient) TWeakObjectPtr<UPDTradeInventoryViewModel> SourceModel;
	uint64 SourceSession = 0;
	bool IsCurrentSource() const;
};
