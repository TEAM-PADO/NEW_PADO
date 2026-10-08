// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PDInventoryItemWidget.generated.h"

class UBorder;
class UImage;
class USizeBox;
class UTextBlock;
class UPDInventoryScreenWidget;

/**
 * 인벤토리 슬롯의 아이템 타일 하나다. 끌기를 시작하는 곳이고, 끄는 동안 커서를 따라가는 모양으로도 쓴다.
 * 왼쪽 버튼으로 끌고, 오른쪽 버튼으로 메뉴를 열고, 올려 두면 정보를 보여 준다.
 *
 *   SizeBox_Root      (SizeBox, 필수) : WBP의 루트다. C++가 칸 크기를 넣는다
 *   Border_Background (Border, 필수)  : 배경. C++는 종류 색으로 틴트만 바꾼다
 *   Image_Icon        (Image, 필수)   : 아이콘. 정의에 아이콘이 없으면 숨는다
 *   SizeBox_Icon      (SizeBox, 선택) : 아이콘 크기 상자. C++가 칸 크기를 넣는다
 *   Text_Label        (TextBlock, 선택) : 이름
 *   Text_Count        (TextBlock, 선택) : 오른쪽 아래 숫자. 쌓인 수량 또는 무기 장전 탄이다
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDInventoryItemWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** 슬롯의 아이템을 그린다. 끄는 모양으로 쓸 때는 Screen이 없어도 된다. */
	void Setup(UPDInventoryScreenWidget* InScreen, const FPDItemInstance& InItem, int32 InSlotIndex, float InCellSize);

	/** 끄는 동안 커서를 따라가는 모양은 아래 칸의 입력을 가리지 않아야 한다. */
	void MakeHitTestInvisibleRecursive();

	/** 이 종류를 등록한 퀵슬롯 번호(0~3)를 표시한다. INDEX_NONE이면 숨긴다. 손에 든 칸이면 강조한다. */
	void SetQuickslot(int32 Quickslot, bool bHeld);

	/** 선택(클릭 후 번호 키 등록 대상) 표시를 켜고 끈다. */
	void SetSelected(bool bInSelected);

	const FPDItemInstance& GetItem() const { return Item; }
	int32 GetSlotIndex() const { return SlotIndex; }

protected:
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent, UDragDropOperation*& OutOperation) override;
	virtual void NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& InMouseEvent) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USizeBox> SizeBox_Root;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> Border_Background;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Image_Icon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<USizeBox> SizeBox_Icon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Label;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Count;

	/** 선택 요소다. 오른쪽 위 퀵슬롯 번호다. 없으면 C++가 Text_Count 모양을 본떠 만든다. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Quickslot;

private:
	void EnsureQuickslotText();
	void RefreshBackground();

	FLinearColor ItemColor = FLinearColor::White;
	bool bSelected = false;

	TWeakObjectPtr<UPDInventoryScreenWidget> Screen;
	FPDItemInstance Item;
	int32 SlotIndex = INDEX_NONE;
};
