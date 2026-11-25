// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UI/Inventory/PDInventoryPartWidget.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PDEquipmentSlotWidget.generated.h"

class UBorder;
class UImage;
class UTextBlock;
class USizeBox;
class UPDInventoryDragDropOperation;
class UPDInventoryScreenWidget;

/**
 * 장착칸 하나다. 종류에 맞는 인벤토리 장비를 놓으면 장착하고, 장착한 아이템을 끌어 옮기거나 버린다.
 * 손에 든 칸은 이름표 색과 문구로 표시한다.
 *
 *   Border_Slot   (Border)    : 아이템이 들어가는 칸. 끄는 동안 놓을 수 있는지에 따라 색이 바뀐다
 *   Image_Icon    (Image)     : 장착 아이템 아이콘. 비었거나 아이콘이 없으면 숨는다
 *   Text_SlotName (TextBlock) : 칸 이름. C++가 채운다
 *   Border_Label   (Border, 선택)    : 이름표 배경. 손에 든 칸이면 강조 색이 된다
 *   Text_ItemName  (TextBlock, 선택) : 장착 아이템 이름, 무기에는 장전 탄도 표시
 *   Panel_Occupied (Widget, 선택)    : 장착돼 있을 때만 보인다
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDEquipmentSlotWidget : public UPDInventoryPartWidget
{
	GENERATED_BODY()

public:
	void Configure(int32 InEquipmentSlot, const FText& InSlotName);
	void SetScreen(UPDInventoryScreenWidget* InScreen);

	/** 장착 아이템과 손에 든 무기칸인지를 그린다. 비었으면 InItem이 null이다. */
	void SetItem(const FPDItemInstance* InItem, bool bInHeld);

	int32 GetEquipmentSlot() const { return EquipmentSlot; }
	/** 일반 장비는 수납과 같은 정사각형, 무기는 같은 높이의 긴 칸으로 표시한다. */
	void SetCellSize(float CellSize);

protected:
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	FPDUIChromeSelection SelectionOutline;

	virtual void NativeOnInitialized() override;
	virtual void NativePreConstruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent, UDragDropOperation*& OutOperation) override;
	virtual void NativeOnDragEnter(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual void NativeOnDragLeave(const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual bool NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;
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

private:
	bool bInvalidDropPreview = false;
	UPROPERTY(Transient)
	TObjectPtr<USizeBox> SlotSize;
	float LayoutCellSize = 80.0f;
	/** 끌기 표시를 지우고 기본 디자인으로 돌린다. 놓을 수 있는지는 테마의 Positive·Negative 색으로 보인다. */
	void RestoreSlotColor();
	void CaptureAuthoredAppearance();
	void RefreshLabel();
	/** 손에 든 칸이면 이름표를 테마 강조색으로 칠한다. */
	void RefreshLabelColor();
	UPROPERTY(Transient)
	FSlateBrush AuthoredSlotBrush;
	FLinearColor AuthoredSlotColor = FLinearColor::White;
	FLinearColor AuthoredLabelColor = FLinearColor::White;
	bool bCapturedAuthoredAppearance = false;

	TWeakObjectPtr<UPDInventoryScreenWidget> Screen;
	FPDItemInstance Item;
	FText SlotName;
	int32 EquipmentSlot = INDEX_NONE;
	bool bHasItem = false;
	bool bPresentationApplied = false;
	bool bHeld = false;
};
