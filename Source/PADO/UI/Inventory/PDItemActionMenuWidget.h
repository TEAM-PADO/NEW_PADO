// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Inventory/PDInventoryPartWidget.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "Inventory/Struct/PDInventoryCommandStruct.h"
#include "PDItemActionMenuWidget.generated.h"

class UBorder;
class UButton;
class UCanvasPanel;
class UPanelWidget;
class UVerticalBox;
class UPDInventoryScreenWidget;
class UPDAuthoredButtonAccent;
enum class EPDItemAction : uint8;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDItemActionMenuDismissedSignature);

/**
 * 아이템 우클릭 메뉴다. 그 아이템에 할 수 있는 동작만 보여 준다. 화면이 하나를 만들어 다시 쓴다.
 * 화면 전체를 덮는 캔버스 안에 바깥 클릭을 받는 판과 커서 위치의 메뉴 상자를 둔다.
 *
 *   Canvas_Root  (CanvasPanel) : WBP의 루트다. 화면 전체를 덮는다
 *   Panel_Menu   (Border)      : 커서 위치에 놓이는 메뉴 상자. Canvas_Root의 직계 자식이어야 한다
 *   Button_Hold  (Button)      : 장착칸 무기를 손에 든다
 *   Button_Equip (Button)      : 인벤토리 무기는 "장착", 장착칸 무기는 "해제"로 글자를 바꿔 쓴다
 *   Button_Split (Button)      : 2개 이상 쌓인 묶음을 나눈다
 *   Button_Drop  (Button)      : 바닥에 버린다
 *   Border_ClickCatcher (Border, 선택)      : 바깥 클릭을 받는 투명 판
 *   Panel_Buttons       (VerticalBox) : 버튼 목록
 *   Button_Quickslot, Button_QuickslotRemove (Button) : 퀵슬롯 등록·해제
 *   Panel_QuickslotNumbers (PanelWidget) : 번호 버튼(Button_Quickslot3~6)을 담는 줄
 *   Button_Use (Button) : 가방의 소모품을 바로 쓴다
 * 모든 동작 버튼은 기존 WBP에서 배치·스타일을 편집하며 C++는 문구·표시 상태·입력만 연결한다.
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDItemActionMenuWidget : public UPDInventoryPartWidget
{
	GENERATED_BODY()

public:
	/** 이 아이템의 동작을 고르고 메뉴 상자를 뷰포트 좌표(DPI 적용) Position에 둔다. */
	void Configure(
		UPDInventoryScreenWidget* InScreen,
		const FPDItemInstance& InItem,
		int32 InSlot,
		bool bInEquipment,
		bool bInHeld,
		int32 InRegisteredQuickslot,
		const FVector2D& Position);

	/** These entry points reuse the same location-aware configuration. */
	void ConfigureForStash(UPDInventoryScreenWidget* InScreen, const FPDItemInstance& InItem, int32 InStashSlot, const FVector2D& Position);
	void ConfigureForLocation(UPDInventoryScreenWidget* InScreen, const FPDItemInstance& InItem, int32 InSlot,
		EPDInventoryLocation InLocation, const FVector2D& Position, bool bHeld = false, int32 InRegisteredQuickslot = INDEX_NONE);

	/** 번호 버튼(3~6)을 보이고 있다. 이때 3~6번 키는 이 메뉴의 아이템을 등록한다. */
	bool IsPickingQuickslot() const { return bPickingQuickslot; }

	const FPDItemInstance& GetItem() const { return Item; }
	int32 GetSlotIndex() const { return SlotIndex; }
	/** 가방 아이템의 메뉴다. 장착칸·창고 메뉴면 false다. */
	bool IsBagItemMenu() const { return Location == EPDInventoryLocation::Inventory; }
	EPDInventoryLocation GetLocation() const { return Location; }
	void RequestSale();

	UPROPERTY(BlueprintAssignable, Category = "PADO|Inventory")
	FPDItemActionMenuDismissedSignature OnDismissed;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bParentEnabled) const override;
	virtual void NativeOnInitialized() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> Canvas_Root;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> Panel_Menu;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Hold;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Equip;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Split;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Drop;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> Button_Sell;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> Button_UnloadAmmo;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> Border_ClickCatcher;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UVerticalBox> Panel_Buttons;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Quickslot;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_QuickslotRemove;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPanelWidget> Panel_QuickslotNumbers;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Use;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> Button_Quickslot3;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> Button_Quickslot4;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> Button_Quickslot5;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> Button_Quickslot6;

private:
	UPROPERTY(Transient) TArray<TObjectPtr<UPDAuthoredButtonAccent>> ActionAccents;
	void RefreshItemHeader();
	void RefreshSaleAction(const struct FPDItemActionData& Data);
	void ExecuteAction(EPDItemAction Action, int32 Quickslot = INDEX_NONE);
	UFUNCTION() void HandleSellClicked();
	UFUNCTION() void HandleUnloadAmmoClicked();
	void ApplyActions(const struct FPDItemActionData& Data);
	UFUNCTION()
	void HandleUseClicked();
	void PositionMenu(const FVector2D& Position);

	UFUNCTION()
	void HandleQuickslotClicked();

	UFUNCTION()
	void HandleQuickslotRemoveClicked();

	UFUNCTION()
	void HandleQuickslotNumber0Clicked();

	UFUNCTION()
	void HandleQuickslotNumber1Clicked();

	UFUNCTION()
	void HandleQuickslotNumber2Clicked();

	UFUNCTION()
	void HandleQuickslotNumber3Clicked();

	void RegisterQuickslot(int32 Quickslot);

	/** 번호 버튼(3~6 순서)이다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> QuickslotNumberButtons;

	FVector2D MenuPosition = FVector2D::ZeroVector;
	int32 RegisteredQuickslot = INDEX_NONE;
	bool bPickingQuickslot = false;

	UFUNCTION()
	void HandleHoldClicked();

	UFUNCTION()
	void HandleEquipClicked();

	UFUNCTION()
	void HandleSplitClicked();

	UFUNCTION()
	void HandleDropClicked();

	TWeakObjectPtr<UPDInventoryScreenWidget> Screen;
	FPDItemInstance Item;
	int32 SlotIndex = INDEX_NONE;
	EPDInventoryLocation Location = EPDInventoryLocation::Inventory;
};
