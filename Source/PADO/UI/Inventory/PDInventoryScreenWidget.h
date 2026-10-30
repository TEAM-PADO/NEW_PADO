// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PADO/Inventory/Struct/PDInventoryCommandStruct.h"
#include "UI/PDActivatableWidget.h"
#include "UI/Inventory/PDInventoryPresentation.h"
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
class UPDLootContainerComponent;
class UPDQuantityDialogWidget;
class UPDStashPageTabsWidget;
class UTextBlock;
class UEditableTextBox;
class UButton;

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
	UPDInventoryScreenWidget(const FObjectInitializer& ObjectInitializer);
	virtual const TSoftObjectPtr<UPDInventoryPresentation>& GetInventoryPresentationOverride() const override { return InventoryPresentation; }
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Inventory Presentation")
	TSoftObjectPtr<UPDInventoryPresentation> InventoryPresentation;

	UPDInventoryComponent* GetInventory() const { return Inventory; }
	float GetCellSize() const;

	/** 보낸 요청의 결과를 기다리는 중이다. 그동안은 새 조작을 받지 않는다. */
	bool IsRequestPending() const { return PendingRequestId != INDEX_NONE; }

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
	 * 더블클릭으로 반대쪽 보관함에 스택 전체를 옮긴다. 상자·창고의 아이템은 가져오고(무기는 빈 장착칸이
	 * 먼저), 인벤토리 아이템은 열어 둔 상자·창고에 넣는다. 반대쪽이 열려 있지 않으면 아무것도 하지 않는다.
	 */
	void QuickMove(const FPDItemInstance& Item, int32 SlotIndex, bool bFromContainer);

	/** 열어 둔 상자·시체다. 없으면 null이다. */
	UPDLootContainerComponent* GetOpenedContainer() const { return BoundContainer; }

	/** 창고지기로 창고를 열어 두었다. */
	bool IsStashOpen() const;

	/**
	 * 창고 탭이다. 창고를 StashPageSize칸씩 나눈 한 쪽만 그린다. Q·E(StashPreviousPageKey/StashNextPageKey)로
	 * 옮기고 끝에서는 반대쪽 끝으로 돈다. 검색 중에는 모든 탭에서 찾고 탭은 고를 수 없다.
	 */
	int32 GetStashPage() const { return StashPage; }
	void SetStashPage(int32 Page);
	/** 이전(-1)·다음(+1) 탭으로 간다. 창고가 열려 있고 검색 중이 아닐 때만 옮겼으면 참이다. */
	bool MoveStashPage(int32 Step);

	// ── 메뉴·툴팁 ───────────────────────────────────────────────

	/** 우클릭 메뉴를 누른 위치(Slate 화면 좌표)에 띄운다. */
	void ShowItemMenu(const FPDItemInstance& Item, int32 SlotIndex, bool bEquipment, const FVector2D& ScreenPosition);

	/** 창고 아이템의 우클릭 메뉴다. 나누기만 있다. 나눌 수 없는 1개 묶음이면 띄우지 않는다. */
	void ShowStashItemMenu(const FPDItemInstance& Item, int32 StashSlot, const FVector2D& ScreenPosition);
	void HideItemMenu();

	void ShowTooltip(const FPDItemInstance& Item);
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
	void SelectItem(const FPDItemInstance& Item, int32 SlotIndex);
	void ClearItemSelection();
	bool IsItemSelected(const FPDItemInstance& Item, int32 SlotIndex) const;

protected:
	virtual void NativeOnInitialized() override;
	virtual void ApplyUITheme() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual bool NativeOnHandleBackAction() override;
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

	UFUNCTION()
	void HandleOpenedContainerChanged();

	UFUNCTION()
	void HandleContainerChanged();

	/** 외부 패널이 그릴 컨테이너를 바꾼다. null이고 창고도 닫혀 있으면 패널을 숨긴다. */
	void BindContainer(UPDLootContainerComponent* Container);
	void RefreshExternal();

	/** 외부 패널에 창고를 그린다. 창고는 개인 물품 상태라 인벤토리가 바뀔 때 함께 다시 그린다. */
	void RefreshStashPanel();

	/** 창고 검색창과 결과 수를 만든다. 외부 패널 섹션 안에서 격자 위에 둔다. */
	void BuildStashSearch();
	UFUNCTION()
	void HandleStashSearchChanged(const FText& Text);
	/** 창고 전체를 정렬한다(종류 → 이름 → 수량, 같은 아이템 묶음 합치기). 서버가 처리한다. */
	UFUNCTION()
	void HandleStashSortClicked();
	/** 창고가 닫히면 검색어를 지우고 검색창을 숨긴다. */
	void ResetStashSearch();

	/** 외부 패널이 화면 오른쪽 끝까지 쓸 수 있는 너비로 창고 칸 수를 정한다. 바뀌면 다시 그린다. */
	void UpdateStashColumns(const FGeometry& ScreenGeometry);

	/** 이 월드에 인벤토리와 함께 여는 창고가 있으면(거점·정거장) 서버에 연다. */
	void TryOpenInventoryStash();

	/** 우클릭 메뉴를 만들어 화면에 올리고, 누른 위치를 메뉴가 쓰는 뷰포트 좌표로 바꾼다. 메뉴 클래스가 없으면 false다. */
	bool PrepareItemMenu(const FVector2D& ScreenPosition, FVector2D& OutViewportPosition);

	/** 반대쪽 보관함(상자·시체 또는 창고)이 열려 있다. */
	bool HasExternal() const { return BoundContainer || IsStashOpen(); }

	/** 받아 주는 칸 없이 끌기가 끝났다. 작업 영역 밖이었으면 바닥에 버린다. */
	UFUNCTION()
	void HandleDragCancelled(UDragDropOperation* Operation);

	void RefreshAll();
	void RefreshSectionTitle();

	/** 요청을 보낸다. 다른 요청을 기다리는 중이면 보내지 않고 false다. */
	bool Submit(const FPDInventoryCommand& Command);
	bool TransferSafePocket(const UPDInventoryDragDropOperation& Operation, EPDInventoryLocation Target, int32 TargetSlot, bool bForceSwap);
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

	/** 커서 아래 가방 아이템이다. 없으면 null이고 OutSlot은 INDEX_NONE이다. */
	const FPDItemInstance* FindHoveredBagItem(int32& OutSlot) const;

	/** 시간 행동이 진행 중이면 다른 안내가 없을 때 안내 줄에 남은 시간을 보인다. HUD 게이지가 이 화면에 가려지기 때문이다. */
	void RefreshUseProgress();

	/** 이 화면에서 사용을 시작한 아이템 이름이다. 진행 안내에 쓴다. */
	FText UsingItemName;
	bool bShowingUseProgress = false;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventoryComponent> Inventory;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventoryCommandComponent> Commands;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySectionWidget> BagSection;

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

	/** 창고일 때만 보이는 검색 줄이다(검색창 + 결과 수). */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> StashSearchRow;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> StashSearchBox;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StashSearchCount;

	UPROPERTY(Transient)
	TObjectPtr<UButton> StashSortButton;

	/** 창고일 때만 보이는 탭 줄이다(검색 줄 아래, 양끝에 이전·다음 탭 키 안내). */
	UPROPERTY(Transient)
	TObjectPtr<UPDStashPageTabsWidget> StashTabs;

	int32 StashPage = 0;
	FString StashFilter;
	/**
	 * 인벤토리와 함께 여는 창고를 다음 Tick에 요청한다. 화면이 활성화되는 순간에는 컨트롤러가 아직 이 화면을
	 * 기억하기 전이라, 그때 창고가 열리면(호스트·혼자는 즉시 열린다) 컨트롤러가 인벤토리를 한 번 더 연다.
	 */
	bool bInventoryStashPending = false;
	/** 창고 칸 수를 마지막으로 정한 화면 너비다. 화면 크기가 바뀔 때만 다시 계산한다. */
	float StashColumnsScreenWidth = -1.0f;

	UPROPERTY(Transient)
	TObjectPtr<UPDLootContainerComponent> BoundContainer;

	/** 이 화면이 이미 본 "정체가 드러난 아이템"이다. 새로 드러난 것만 알리려고 둔다. */
	TSet<FGuid> KnownRevealedIds;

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
