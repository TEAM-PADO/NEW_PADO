// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PDEquipmentSlotWidget.generated.h"

class UBorder;
class UImage;
class UTextBlock;
class UPDInventoryDragDropOperation;
class UPDInventoryScreenWidget;

/**
 * 장착칸 하나다. 인벤토리 무기를 놓으면 장착하고, 장착한 무기를 끌어 옮기거나 버린다.
 * 손에 든 칸은 이름표 색과 문구로 표시한다.
 *
 *   Border_Slot   (Border)    : 아이템이 들어가는 칸. 끄는 동안 놓을 수 있는지에 따라 색이 바뀐다
 *   Image_Icon    (Image)     : 장착 무기 아이콘. 비었거나 아이콘이 없으면 숨는다
 *   Text_SlotName (TextBlock) : 칸 이름. C++가 채운다
 *   Border_Label   (Border, 선택)    : 이름표 배경. 손에 든 칸이면 강조 색이 된다
 *   Text_ItemName  (TextBlock, 선택) : 장착 무기 이름과 장전 탄
 *   Panel_Occupied (Widget, 선택)    : 장착돼 있을 때만 보인다
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDEquipmentSlotWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void Configure(int32 InEquipmentSlot, const FText& InSlotName);
	void SetScreen(UPDInventoryScreenWidget* InScreen);

	/** 장착 무기와 손에 든 칸인지를 그린다. 비었으면 InItem이 null이다. */
	void SetItem(const FPDItemInstance* InItem, bool bInHeld);

	int32 GetEquipmentSlot() const { return EquipmentSlot; }

protected:
	virtual void NativeOnInitialized() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent, UDragDropOperation*& OutOperation) override;
	virtual void NativeOnDragEnter(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual void NativeOnDragLeave(const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual bool NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual void NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& InMouseEvent) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> Border_Slot;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Image_Icon;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_SlotName;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> Border_Label;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_ItemName;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> Panel_Occupied;

	/** 끄는 아이템을 놓을 수 있을 때 칸 색이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory")
	FLinearColor DropValidColor = FLinearColor(0.2f, 0.7f, 0.2f, 1.0f);

	/** 끄는 아이템을 놓을 수 없을 때 칸 색이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory")
	FLinearColor DropInvalidColor = FLinearColor(0.7f, 0.15f, 0.15f, 1.0f);

private:
	void RestoreSlotColor();
	void RefreshLabel();

	TWeakObjectPtr<UPDInventoryScreenWidget> Screen;
	FPDItemInstance Item;
	FText SlotName;
	int32 EquipmentSlot = INDEX_NONE;
	bool bHasItem = false;
	bool bHeld = false;

	/** 디자이너가 정한 칸·이름표 색이다. 강조를 끌 때 되돌린다. */
	FLinearColor DesignSlotColor = FLinearColor::White;
	FLinearColor DesignLabelColor = FLinearColor::White;
};
