// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Inventory/PDInventoryLayout.h"
#include "UI/Inventory/PDInventoryPartWidget.h"
#include "PDEquipmentPanelWidget.generated.h"

class UButton;
class UTextBlock;
class UPDEquipmentSlotWidget;
class UPDInventoryComponent;
struct FPDInventoryItemViewData;
class UPDInventoryScreenWidget;

/**
 * 장비 패널이다. 캐릭터 실루엣 위에 장착칸을 직접 배치해 이름을 준다.
 *
 *   Slot_PrimaryWeapon   (WBP_EquipmentSlot) : 장착칸 0번(1번 키)
 *   Slot_SecondaryWeapon (WBP_EquipmentSlot) : 장착칸 1번(2번 키)
 *   Text_PanelTitle (TextBlock, 선택) : "장비"
 *
 * Slot_Headwear·Slot_UpperBody·Slot_Backpack도 WBP_EquipmentSlot을 사용하며
 * 2~4번 착용 장비칸이다. Button_Stats는 숨긴다.
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDEquipmentPanelWidget : public UPDInventoryPartWidget
{
	GENERATED_BODY()

public:
	void SetScreen(UPDInventoryScreenWidget* InScreen);

	/** 장착칸 내용과 손에 든 칸을 다시 그린다. */
	void Refresh(const UPDInventoryComponent& Inventory);
	void RefreshViewData(const TArray<FPDInventoryItemViewData>& Items);
	void SetCellSize(float CellSize);
	void SetColumnCount(int32 Columns);
	/** The protected storage remains owned by the screen; its host is authored in WBP. */
	void SetSafePocketContent(UWidget* Content);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance")
	FPDInventoryFrameAppearance AssembledFrame;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDEquipmentSlotWidget> Slot_PrimaryWeapon;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDEquipmentSlotWidget> Slot_SecondaryWeapon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_PanelTitle;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDEquipmentSlotWidget> Slot_Headwear;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDEquipmentSlotWidget> Slot_Backpack;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDEquipmentSlotWidget> Slot_UpperBody;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> Button_Stats;

private:
	TArray<UPDEquipmentSlotWidget*, TInlineAllocator<5>> GetEquipmentSlots() const;
};
