// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PADO/Inventory/Struct/PDInventoryCommandStruct.h"
#include "UI/PDActivatableWidget.h"
#include "PDInventoryScreenWidget.generated.h"

class UBorder;
class UPDEquipmentPanelWidget;
class UPDInventoryCommandComponent;
class UPDInventoryComponent;
class UPDInventoryContainerPanelWidget;
class UPDInventoryDragDropOperation;
class UPDInventorySectionWidget;
class UPDInventorySlotGridWidget;
class UPDItemActionMenuWidget;
class UPDItemTooltipWidget;
class UPDQuantityDialogWidget;
class UTextBlock;

/**
 * 인벤토리 화면 전체다. Tab·I로 GameMenu 레이어에 열고 Tab·I·Esc로 닫는다.
 * 아이템을 눌러 선택한 뒤 3~6번 키를 누르면 그 종류를 퀵슬롯에 등록한다.
 * 배치: [장비 패널] | [인벤토리(가방)] | [외부 패널(상자·시체, 아직 쓰지 않음)]
 *
 * 화면은 소유 클라이언트에 복제된 인벤토리를 그대로 그리고, 조작은 모두 명령 컴포넌트로
 * 서버에 요청한다. 화면이 내용을 미리 바꾸지 않으므로 서버가 거절하면 화면도 그대로다.
 * 요청 하나를 보내면 결과와 그 결과의 인벤토리 복제가 도착할 때까지 다음 조작을 받지 않는다.
 *
 * WBP에서 이름을 맞춰야 하는 위젯:
 *   Widget_EquipmentPanel  (WBP_EquipmentPanel)          : 장비 패널
 *   Widget_PlayerInventory (WBP_InventoryContainerPanel) : 인벤토리 컬럼
 *   Panel_WorkArea         (Widget)                      : 작업 영역. 끌어 놓은 곳이 이 영역 밖이면 바닥에 버린다
 *   Widget_ExternalInventory (WBP_InventoryContainerPanel, 선택) : 상자·시체 컬럼. 지금은 숨긴다
 *   Border_ScreenDim (Border, 선택) : 뒤 화면을 덮는 배경
 *   Text_Status      (TextBlock, 선택) : 거절 이유 등 짧은 안내
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDInventoryScreenWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDInventoryScreenWidget(const FObjectInitializer& ObjectInitializer);

	UPDInventoryComponent* GetInventory() const { return Inventory; }
	float GetCellSize() const;

	/** 보낸 요청의 결과를 기다리는 중이다. 그동안은 새 조작을 받지 않는다. */
	bool IsRequestPending() const { return PendingRequestId != INDEX_NONE; }

	// ── 끌어 놓기 ───────────────────────────────────────────────

	/** 아이템 끌기를 시작한다. 요청을 기다리는 중이면 null이다. */
	UPDInventoryDragDropOperation* BeginDrag(const FPDItemInstance& Item, int32 SourceSlot, bool bFromEquipment);

	/** 인벤토리 슬롯에 놓을 수 있는가. 끌기 미리보기 색에 쓴다. */
	bool CanDropOnInventorySlot(const UPDInventoryDragDropOperation& Operation, int32 TargetSlot, bool bForceSwap) const;

	/** 인벤토리 슬롯에 놓는다. 옮기기·합치기·바꾸기·해제·장착 맞바꾸기 중 맞는 요청을 보낸다. */
	bool DropOnInventorySlot(UPDInventoryDragDropOperation& Operation, int32 TargetSlot, bool bForceSwap);

	bool CanDropOnEquipmentSlot(const UPDInventoryDragDropOperation& Operation, int32 EquipmentSlot) const;

	/** 장착칸에 놓는다. 인벤토리 무기는 장착하고, 다른 장착칸의 무기는 옮기거나 맞바꾼다. */
	bool DropOnEquipmentSlot(UPDInventoryDragDropOperation& Operation, int32 EquipmentSlot);

	// ── 메뉴·툴팁 ───────────────────────────────────────────────

	/** 우클릭 메뉴를 누른 위치(Slate 화면 좌표)에 띄운다. */
	void ShowItemMenu(const FPDItemInstance& Item, int32 SlotIndex, bool bEquipment, const FVector2D& ScreenPosition);
	void HideItemMenu();

	void ShowTooltip(const FPDItemInstance& Item);
	void HideTooltip();

	// ── 메뉴 동작 ───────────────────────────────────────────────

	/** 장착칸의 무기를 손에 든다. */
	void RequestHold(int32 EquipmentSlot);

	/** 인벤토리의 무기를 장착한다. 빈 장착칸, 없으면 손에 든 칸, 없으면 첫 칸과 맞바꾼다. */
	void RequestEquip(const FPDItemInstance& Item, int32 InventorySlot);

	/** 장착칸의 무기를 인벤토리 첫 빈 슬롯으로 뺀다. */
	void RequestUnequip(const FPDItemInstance& Item, int32 EquipmentSlot);

	/** 수량을 물어 떼어 낸다. 떼어 낸 묶음은 첫 빈 슬롯에 놓인다. */
	void RequestSplit(const FPDItemInstance& Item, int32 InventorySlot);

	/** 바닥에 버린다. 2개 이상 쌓인 묶음은 수량을 묻는다. */
	void RequestDrop(const FPDItemInstance& Item, int32 SlotIndex, bool bEquipment);

	/**
	 * 아이템 종류를 퀵슬롯(0~3 = 3~6번)에 등록한다. 등록할 수 없는 아이템과 이미 다른 번호에 있는
	 * 종류는 보내지 않고 안내만 한다(번호를 옮기려면 먼저 해제한다).
	 */
	void RequestRegisterQuickslot(const FPDItemInstance& Item, int32 InventorySlot, int32 Quickslot);

	/** 퀵슬롯 등록을 푼다. */
	void RequestUnregisterQuickslot(int32 Quickslot);

	// ── 선택 ────────────────────────────────────────────────────

	/** 인벤토리 아이템을 선택한다. 선택한 채 3~6번 키를 누르면 퀵슬롯에 등록한다. */
	void SelectItem(const FPDItemInstance& Item, int32 SlotIndex);
	void ClearItemSelection();
	bool IsItemSelected(const FPDItemInstance& Item, int32 SlotIndex) const;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual bool NativeOnHandleBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual bool NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDEquipmentPanelWidget> Widget_EquipmentPanel;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDInventoryContainerPanelWidget> Widget_PlayerInventory;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> Panel_WorkArea;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UPDInventoryContainerPanelWidget> Widget_ExternalInventory;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> Border_ScreenDim;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Status;

	/** 안내 문구를 보여 주는 시간(초)이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory", meta = (ClampMin = "0.5"))
	float StatusDuration = 4.0f;

	/** 결과가 오지 않아도 이 시간(초)이 지나면 다시 조작을 받는다. 연결이 끊긴 경우 등이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory", meta = (ClampMin = "0.5"))
	float PendingTimeout = 3.0f;

private:
	/** 인벤토리와 명령 컴포넌트를 찾아 연결한다. PlayerState 복제 전이면 false고 Tick에서 다시 시도한다. */
	bool TryBindInventory();
	void UnbindInventory();

	UFUNCTION()
	void HandleInventoryChanged();

	UFUNCTION()
	void HandleCommandCompleted(const FPDInventoryCommandResult& Result);

	UFUNCTION()
	void HandleItemMenuDismissed();

	/** 받아 주는 칸 없이 끌기가 끝났다. 작업 영역 밖이었으면 바닥에 버린다. */
	UFUNCTION()
	void HandleDragCancelled(UDragDropOperation* Operation);

	void RefreshAll();
	void RefreshSectionTitle();

	/** 요청을 보낸다. 다른 요청을 기다리는 중이면 보내지 않고 false다. */
	bool Submit(const FPDInventoryCommand& Command);
	void ClearPending();

	void ShowStatus(const FText& Message);

	/** 수량 입력창을 Modal 레이어에 띄운다. 확인하면 OnConfirmed에 수량을 넘긴다. */
	void AskQuantity(const FText& Title, const FPDItemInstance& Item, int32 MinQuantity, int32 MaxQuantity, int32 DefaultQuantity, TFunction<void(int32)> OnConfirmed);
	void CloseQuantityDialog();

	/** 끈 아이템의 기대값으로 요청을 만든다. */
	static FPDInventoryCommand MakeCommand(EPDInventoryCommandType Type, const FPDItemInstance& Source, int32 SourceSlot);

	/** 바닥에 버리는 요청이다. 장착칸이면 무기 전체, 인벤토리면 Quantity만큼이다. */
	void SubmitDrop(const FPDItemInstance& Item, int32 SlotIndex, bool bEquipment, int32 Quantity);

	bool IsInsideWorkArea(const FVector2D& ScreenPosition) const;

	/** 선택한 아이템이 아직 그 슬롯에 있으면 그 아이템이다. */
	const FPDItemInstance* FindSelectedItem() const;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventoryComponent> Inventory;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventoryCommandComponent> Commands;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySectionWidget> BagSection;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySlotGridWidget> BagGrid;

	UPROPERTY(Transient)
	TObjectPtr<UPDItemActionMenuWidget> ItemMenu;

	UPROPERTY(Transient)
	TObjectPtr<UPDItemTooltipWidget> Tooltip;

	TWeakObjectPtr<UPDQuantityDialogWidget> QuantityDialog;

	/** 결과를 기다리는 요청 번호다. 없으면 INDEX_NONE이다. */
	int32 PendingRequestId = INDEX_NONE;

	/** 결과가 온 뒤 이 Revision의 인벤토리가 도착할 때까지 기다린다. 없으면 INDEX_NONE이다. */
	int32 PendingRevision = INDEX_NONE;

	/** 결과를 받은 가장 큰 요청 번호다. 리슨 호스트는 보내는 도중에 결과가 온다. */
	int32 LastCompletedRequestId = 0;

	float PendingElapsed = 0.0f;
	float StatusRemaining = 0.0f;
	bool bTooltipVisible = false;

	/** 요청을 보내는 중이다. 리슨 호스트는 이 사이에 결과가 온다. */
	bool bSubmitting = false;

	/** 선택한 인벤토리 슬롯과 그때의 아이템 ID다. 없으면 INDEX_NONE이다. */
	int32 SelectedSlotIndex = INDEX_NONE;
	FGuid SelectedItemId;
};
