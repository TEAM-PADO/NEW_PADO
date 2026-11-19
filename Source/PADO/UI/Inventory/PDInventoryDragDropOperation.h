// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/DragDropOperation.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "UI/Inventory/PDInventoryViewData.h"
#include "PDInventoryDragDropOperation.generated.h"

/**
 * 인벤토리 화면에서 아이템 하나를 끄는 동작이다. 인벤토리 슬롯과 장착칸에서 시작한다.
 *
 * 놓은 곳이 화면의 작업 영역 밖이면 바닥에 버린다. 끈 타일은 그사이 인벤토리가 바뀌어
 * 다시 만들어질 수 있으므로, 버리기는 타일이 아니라 화면이 이 동작의 OnDragCancelled에서 처리한다.
 */
UCLASS()
class PADO_API UPDInventoryDragDropOperation : public UDragDropOperation
{
	GENERATED_BODY()

public:
	FPDInventoryDragData GetIntent() const
	{
		FPDInventoryDragData Intent;
		Intent.Item = Item;
		Intent.SourceSlot = SourceSlot;
		Intent.bFromEquipment = bFromEquipment;
		Intent.bFromSafePocket = bFromSafePocket;
		Intent.bChooseQuantity = bChooseQuantity;
		Intent.bFromContainer = bFromContainer;
		Intent.SourceLocation = bFromSafePocket ? EPDInventoryLocation::SafePocket : SourceLocation;
		Intent.SourceContainer = SourceContainer;
		return Intent;
	}
	/** 끌기 시작할 때 본 아이템이다. 요청의 기대값(ID·수량)으로 쓴다. */
	FPDItemInstance Item;

	/** 인벤토리 슬롯 번호다. bFromEquipment면 장착칸 번호다. */
	int32 SourceSlot = INDEX_NONE;

	bool bFromEquipment = false;
	bool bFromSafePocket = false;
	bool bChooseQuantity = false;

	/** 열어 둔 상자·시체·창고의 칸에서 끌었다. SourceSlot은 그 칸이다. 바닥에 버리지 않는다. */
	bool bFromContainer = false;
	EPDInventoryLocation SourceLocation = EPDInventoryLocation::Inventory;
	TWeakObjectPtr<UPDLootContainerComponent> SourceContainer;

	/** 화면의 작업 영역 안에 놓았다. 받아 주는 칸이 없었어도 아이템은 제자리에 남는다. */
	bool bDroppedInsideScreen = false;

	/** 화면 배경(작업 영역 밖)에 놓았다. 끌기가 끝나면 바닥에 버린다. */
	bool bDroppedOutsideWorkArea = false;
};
