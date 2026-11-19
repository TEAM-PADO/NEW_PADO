// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PADO/Inventory/Struct/PDInventoryCommandStruct.h"
#include "UI/PDActivatableWidget.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "PDInventoryScreenWidget.generated.h"

class UBorder;
class UPDEquipmentPanelWidget;
class UPDInventoryComponent;
class UPDInventoryViewModel;
struct FPDInventoryQuantityRequest;
struct FPDInventoryItemViewData;
class UPDInventoryContainerPanelWidget;
class UPDInventoryDragDropOperation;
class UPDInventorySectionWidget;
class UPDInventorySlotGridWidget;
class UPDItemActionMenuWidget;
class UPDItemTooltipWidget;
class UPDLootContainerComponent;
class UPDQuantityDialogWidget;
class UPDStashPageTabsWidget;
class UTextBlock;
class APDServiceNPC;
class UPDTradeViewModel;
class UPDServiceTradeBinding;
enum class EPDItemAction : uint8;

/**
 * 인벤토리 화면 전체다. Tab·I로 GameMenu 레이어에 열고 Tab·I·Esc로 닫는다.
 * 아이템을 눌러 선택한 뒤 3~6번 키를 누르면 그 종류를 퀵슬롯에 등록한다.
 * 배치: [장비 패널] | [인벤토리(가방)] | [외부 패널(연 상자·시체)]
 * 상자·시체를 열면 서버가 알려 오고 외부 패널에 그 내용을 그린다. 끌어 놓기·더블클릭으로 가져오고 넣는다.
 *
 * 화면은 소유 클라이언트에 복제된 인벤토리를 그대로 그리고, 조작은 모두 명령 컴포넌트로
 * 서버에 요청한다. 화면이 내용을 미리 바꾸지 않으므로 서버가 거절하면 화면도 그대로다.
 * 요청 하나를 보내면 결과와 그 결과의 인벤토리 복제가 도착할 때까지 다음 조작을 받지 않는다.
 *
 * WBP에서 이름을 맞춰야 하는 위젯:
 *   Widget_EquipmentPanel  (WBP_EquipmentPanel)          : 장비 패널
 *   Widget_PlayerInventory (WBP_InventoryContainerPanel) : 인벤토리 컬럼
 *   Panel_WorkArea         (Widget)                      : 작업 영역. 끌어 놓은 곳이 이 영역 밖이면 바닥에 버린다
 *   Widget_ExternalInventory (WBP_InventoryContainerPanel, 선택) : 상자·시체·창고 컬럼. 연 것이 없으면 숨긴다
 *   Border_ScreenDim (Border, 선택) : 뒤 화면을 덮는 배경
 *   Text_Status      (TextBlock, 선택) : 거절 이유 등 짧은 안내
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDInventoryScreenWidget : public UPDActivatableWidget, public IPDInventoryPresentationProvider
{
	GENERATED_BODY()

public:
	/** Reuses the real inventory in the station's final loadout review. UI callbacks only. */
	void ConfigureDepartureReview(FSimpleDelegate ReadyAction);
	void SetDepartureReviewAction(const FText& Label, bool bEnabled, const FText& Reason);
	UPDInventoryScreenWidget(const FObjectInitializer& ObjectInitializer);
	virtual const TSoftObjectPtr<UPDInventoryPresentation>& GetInventoryPresentationOverride() const override { return InventoryPresentation; }
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Inventory Presentation")
	TSoftObjectPtr<UPDInventoryPresentation> InventoryPresentation;
	/** Logical-pixel layout presets authored in the screen WBP; zero disables this layout. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Inventory Layout")
	float CompactLayoutBelowWidth = 0.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Inventory Layout")
	FVector WideColumnWidths = FVector::ZeroVector;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Inventory Layout")
	FVector CompactColumnWidths = FVector::ZeroVector;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Inventory Layout", meta=(ClampMin="1"))
	int32 CompactInventoryColumns = 3;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Inventory Layout", meta=(ClampMin="1"))
	int32 WideEquipmentColumns = 3;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Inventory Layout", meta=(ClampMin="1"))
	int32 CompactEquipmentColumns = 2;

	UPDInventoryComponent* GetInventory() const;
	UFUNCTION(BlueprintPure, Category = "PADO|Inventory")
	UPDInventoryViewModel* GetInventoryViewModel() const { return ViewModel; }
	float GetCellSize() const;

	/** 보낸 요청의 결과를 기다리는 중이다. 그동안은 새 조작을 받지 않는다. */
	bool IsRequestPending() const;
	/** Station inventory sale reuses the authoritative NPC trade endpoint. */
	int64 GetInventorySaleUnitPrice(const FPDItemInstance& Item) const;
	void RequestInventorySale(const FPDItemInstance& Item, int32 SlotIndex, bool bStash);
	/** Allows the inventory to own its short-lived sale session without opening the NPC screen. */
	bool OwnsInventorySaleSession(const APDServiceNPC* NPC) const;

	// ── 끌어 놓기 ───────────────────────────────────────────────

	/** 아이템 끌기를 시작한다. 요청을 기다리는 중이면 null이다. bFromContainer면 열어 둔 상자·시체의 칸이다. */
	UPDInventoryDragDropOperation* BeginDrag(const FPDItemInstance& Item, int32 SourceSlot, bool bFromEquipment, bool bFromContainer = false);

	/** 인벤토리 슬롯에 놓을 수 있는가. 끌기 미리보기 색에 쓴다. */
	bool CanDropOnInventorySlot(const UPDInventoryDragDropOperation& Operation, int32 TargetSlot, bool bForceSwap) const;

	/** 인벤토리 슬롯에 놓는다. 옮기기·합치기·바꾸기·해제·장착 맞바꾸기 중 맞는 요청을 보낸다. */
	bool DropOnInventorySlot(UPDInventoryDragDropOperation& Operation, int32 TargetSlot, bool bForceSwap);
	bool CanDropOnSafePocket(const UPDInventoryDragDropOperation& Operation) const;
	bool DropOnSafePocket(UPDInventoryDragDropOperation& Operation, bool bForceSwap);
	void WithdrawSafePocket(const FPDItemInstance& Item, bool bChooseQuantity = false);

	bool CanDropOnEquipmentSlot(const UPDInventoryDragDropOperation& Operation, int32 EquipmentSlot) const;

	/** 장착칸에 놓는다. 종류에 맞는 장비를 장착·이동·교환하며, 상자의 장비는 빈 호환 칸에 넣는다. */
	bool DropOnEquipmentSlot(UPDInventoryDragDropOperation& Operation, int32 EquipmentSlot);

	bool CanDropOnContainerSlot(const UPDInventoryDragDropOperation& Operation, int32 ContainerSlot, bool bForceSwap) const;

	/**
	 * 열어 둔 상자·시체·창고의 칸에 놓는다. 인벤토리·장착칸의 아이템을 넣는다. 상자 안에서 끈 것은
	 * 제자리고, 창고 안에서 끈 것은 옮기기·합치기·바꾸기(Ctrl이면 바꾸기)다.
	 */
	bool DropOnContainerSlot(UPDInventoryDragDropOperation& Operation, int32 ContainerSlot, bool bForceSwap);

	/**
	 * 창고 검색 보기에 놓는다. 인벤토리·장착칸의 아이템은 창고 빈 칸에 자동으로 넣고, 창고 안에서 끈 것은
	 * 자리를 옮기지 않고 "검색을 지우면 옮길 수 있다"고 알린다.
	 */
	bool DropOnFilteredStash(UPDInventoryDragDropOperation& Operation);

	/**
	 * Shift+클릭과 더블클릭은 같은 빠른 이동이다. 외부 무기는 빈 무기 칸을 먼저 쓰고,
	 * 무기 칸이 차 있거나 다른 종류면 가방으로 가져온다.
	 */
	void QuickMove(const FPDItemInstance& Item, int32 SlotIndex, bool bFromContainer);
	void RequestQuickTransfer(const FPDItemInstance& Item, int32 SlotIndex, EPDInventoryLocation Source);
	FReply HandleItemLeftPress(UUserWidget& Source, const FPDItemInstance& Item, int32 SlotIndex,
		EPDInventoryLocation Location, const FPointerEvent& Event, bool bDoubleClick = false);
	FReply HandleItemLeftRelease(const UUserWidget& Source, const FPDItemInstance& Item, int32 SlotIndex,
		EPDInventoryLocation Location, const FGeometry& Geometry, const FPointerEvent& Event);
	void CancelItemPress(const UUserWidget& Source);

	/** 열어 둔 상자·시체다. 없으면 null이다. */
	UPDLootContainerComponent* GetOpenedContainer() const;

	/** 창고지기로 창고를 열어 두었다. */
	bool IsStashOpen() const;

	/**
	 * 창고 탭이다. 창고를 StashPageSize칸씩 나눈 한 쪽만 그린다. Q·E(StashPreviousPageKey/StashNextPageKey)로
	 * 옮기고 끝에서는 반대쪽 끝으로 돈다. 검색 중에는 모든 탭에서 찾고 탭은 고를 수 없다.
	 */
	int32 GetStashPage() const;
	void SetStashPage(int32 Page);
	/** 이전(-1)·다음(+1) 탭으로 간다. 창고가 열려 있고 검색 중이 아닐 때만 옮겼으면 참이다. */
	bool MoveStashPage(int32 Step);

	// ── 메뉴·툴팁 ───────────────────────────────────────────────

	/** 우클릭 메뉴를 누른 위치(Slate 화면 좌표)에 띄운다. */
	void ShowItemMenu(const FPDItemInstance& Item, int32 SlotIndex, bool bEquipment, const FVector2D& ScreenPosition);

	/** 창고 아이템의 나누기·버리기·판매 메뉴다. */
	void ShowStashItemMenu(const FPDItemInstance& Item, int32 StashSlot, const FVector2D& ScreenPosition);
	void ShowItemMenuAtLocation(const FPDItemInstance& Item, int32 SlotIndex, EPDInventoryLocation Location, const FVector2D& ScreenPosition);
	void HideItemMenu();

	void ShowTooltip(const FPDItemInstance& Item, EPDInventoryLocation Location = EPDInventoryLocation::Inventory);
	void HideTooltip();

	// ── 메뉴 동작 ───────────────────────────────────────────────

	/** 장착칸의 무기를 손에 든다. */
	void RequestHold(int32 EquipmentSlot);

	/** 인벤토리의 장비를 종류에 맞는 칸에 장착한다. 무기는 빈 칸, 선택된 호환 칸, 첫 호환 칸 순서다. */
	void RequestEquip(const FPDItemInstance& Item, int32 InventorySlot);

	/** 장착 아이템을 인벤토리 첫 빈 슬롯으로 뺀다. */
	void RequestUnequip(const FPDItemInstance& Item, int32 EquipmentSlot);

	/** 수량을 물어 떼어 낸다. 떼어 낸 묶음은 첫 빈 슬롯에 놓인다. */
	void RequestSplit(const FPDItemInstance& Item, int32 InventorySlot);

	/** 창고의 묶음을 수량을 물어 떼어 낸다. 떼어 낸 묶음은 창고의 첫 빈 칸에 놓인다. */
	void RequestStashSplit(const FPDItemInstance& Item, int32 StashSlot);

	/** 바닥에 버린다. 2개 이상 쌓인 묶음은 수량을 묻는다. */
	void RequestDrop(const FPDItemInstance& Item, int32 SlotIndex, bool bEquipment);
	void RequestStashDrop(const FPDItemInstance& Item, int32 StashSlot);
	void RequestUnloadAmmo(const FPDItemInstance& Item,int32 SourceIndex,bool bStash);
	void RequestItemAction(EPDItemAction Action, const FPDItemInstance& Item, int32 SlotIndex, EPDInventoryLocation Location, int32 Quickslot = INDEX_NONE);
	void RefreshStationStorageButton();

	/**
	 * 아이템 종류를 퀵슬롯(0~3 = 3~6번)에 등록한다. 다른 번호의 기존 등록은 새 번호로 옮긴다.
	 * 등록할 수 없는 아이템이나 이미 같은 번호에 있는 종류는 보내지 않고 안내만 한다.
	 */
	void RequestRegisterQuickslot(const FPDItemInstance& Item, int32 InventorySlot, int32 Quickslot);

	/** 퀵슬롯 등록을 푼다. */
	void RequestUnregisterQuickslot(int32 Quickslot);

	/** 가방의 소모품을 손에 들지 않고 바로 쓴다. 화면은 열어 둔 채 남은 시간을 안내 줄에 보인다. */
	void RequestUse(const FPDItemInstance& Item, int32 InventorySlot);

	// ── 선택 ────────────────────────────────────────────────────

	/** 인벤토리 아이템을 선택한다. 선택한 채 3~6번 키를 누르면 퀵슬롯에 등록한다. */
	void SelectItem(const FPDItemInstance& Item, int32 SlotIndex, EPDInventoryLocation Location = EPDInventoryLocation::Inventory);
	void ClearItemSelection();
	bool IsItemSelected(const FPDItemInstance& Item, int32 SlotIndex) const;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void ApplyUITheme() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual bool HandleScreenBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual bool NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;

	/**
	 * 열어 둔 상자·시체에서 이 플레이어가 아이템 하나의 정체를 확인했다. 좋은 아이템이면 bHighlight다.
	 * 소리·효과는 WBP에서 연결한다. 화면을 열 때 이미 드러나 있던 아이템은 알리지 않는다.
	 */
	UFUNCTION(BlueprintImplementableEvent, Category = "PADO|Inventory")
	void OnContainerItemRevealed(const FPDItemInstance& Item, bool bHighlight);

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

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Inventory", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Status;

	/** 안내 문구를 보여 주는 시간(초)이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory", meta = (ClampMin = "0.5"))
	float StatusDuration = 4.0f;

	/** 결과가 오지 않아도 이 시간(초)이 지나면 다시 조작을 받는다. 연결이 끊긴 경우 등이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory", meta = (ClampMin = "0.5"))
	float PendingTimeout = 3.0f;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDInventorySaleRefreshTest;
#endif
	APDServiceNPC* FindInventorySaleNPC() const;
	void BeginInventorySale(const FPDItemInstance& Item, int32 SlotIndex, bool bStash, int32 Quantity);
	void AdvanceInventorySale(float DeltaSeconds);
	void EndInventorySale(const FText& Message, bool bRestoreStash);
	UPROPERTY(Transient) TObjectPtr<UPDTradeViewModel> InventorySaleModel;
	UPROPERTY(Transient) TObjectPtr<UPDServiceTradeBinding> InventorySaleBinding;
	TWeakObjectPtr<APDServiceNPC> InventorySaleNPC;
	TWeakObjectPtr<APDServiceNPC> InventorySalePreviousNPC;
	FPDItemInstance InventorySaleItem;
	int32 InventorySaleSlot = INDEX_NONE;
	int32 InventorySaleQuantity = 0;
	bool bInventorySaleStash = false;
	bool bInventorySalePending = false;
	bool bInventorySaleSubmitted = false;
	float InventorySaleElapsed = 0.f;
	FSimpleDelegate DepartureReadyAction;
	bool bDepartureReview = false;
	void EnsureViewModel();
	void UnbindViewModel();
	bool HasCurrentView() const;
	void ApplyViewData(bool bExternalOnly);
	void RefreshAll();
	void RefreshExternal();
	void RefreshSelection();
	/** Optional authored loadout hosts; reads existing inventory data only. */
	void RefreshAuthoredQuickslots();
	void UpdateAuthoredLayout(const FGeometry& Geometry);
	TOptional<bool> bCompactAuthoredLayout;
	void HandleQuantityRequest(const FPDInventoryQuantityRequest& Request);
	void HandleContainerRevealed(const FPDItemInstance& Item, bool bHighlight);

	UFUNCTION() void HandleItemMenuDismissed();
	UFUNCTION() void HandleStashSearchChanged(const FText& Text);
	UFUNCTION() void HandleStashSortClicked();
	UFUNCTION() void HandleDragCancelled(UDragDropOperation* Operation);
	void UpdateStashColumns(const FGeometry& ScreenGeometry);
	bool PrepareItemMenu(const FVector2D& ScreenPosition, FVector2D& OutViewportPosition);
	bool HasExternal() const;
	void CloseQuantityDialog();
	bool IsInsideWorkArea(const FVector2D& ScreenPosition) const;
	const FPDItemInstance* FindSelectedItem() const;
	const FPDItemInstance* FindHoveredBagItem(int32& OutSlot) const;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "PADO|Inventory", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDInventoryViewModel> ViewModel;
	int32 ViewSession = 0;
	int64 OpenQuantityRequestId = 0;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySectionWidget> BagSection;

	UPROPERTY(Transient) TObjectPtr<UPDInventorySectionWidget> BackpackSection;
	UPROPERTY(Transient) TObjectPtr<UPDInventorySlotGridWidget> BackpackGrid;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySectionWidget> SafePocketSection;
	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySlotGridWidget> SafePocketGrid;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySlotGridWidget> BagGrid;

	/** 조끼가 더한 칸이다. 조끼 칸이 없으면 숨긴다. */
	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySectionWidget> BodyArmorSection;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySlotGridWidget> BodyArmorGrid;


	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySectionWidget> ExternalSection;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySlotGridWidget> ExternalGrid;

	/** WBP가 소유하는 검색·정렬·탭 줄과 외부 격자 자리다. */
	UPROPERTY(Transient)
	TObjectPtr<UPDStashPageTabsWidget> StashTabs;

	/** Actual geometry belongs to the view, independently of the model's page/filter data. */
	float StashColumnsAvailableWidth = -1.0f;

	UPROPERTY(Transient)
	TObjectPtr<UPDItemActionMenuWidget> ItemMenu;

	UPROPERTY(Transient)
	TObjectPtr<UPDItemTooltipWidget> Tooltip;

	TWeakObjectPtr<UPDQuantityDialogWidget> QuantityDialog;

	bool bTooltipVisible = false;
	FPDItemInstance TooltipItem;
	EPDInventoryLocation TooltipLocation = EPDInventoryLocation::Inventory;
	int32 TooltipSlot = INDEX_NONE;
	int32 TooltipQuickslot = INDEX_NONE;
	FText TooltipExternalTitle;
	FText TooltipQuickTransferHint;
	const FPDInventoryItemViewData* FindTooltipRow() const;
	void RefreshTooltip();
	bool CanIssueItemCommand() const { return HasCurrentView() && !IsRequestPending(); }

	struct FQuickTransferPress
	{
		TWeakObjectPtr<UUserWidget> Source;
		FGuid ItemId;
		int32 SlotIndex;
		EPDInventoryLocation Location;
		uint32 UserIndex;
		uint32 PointerIndex;
	};
	TOptional<FQuickTransferPress> QuickTransferPress;
};
