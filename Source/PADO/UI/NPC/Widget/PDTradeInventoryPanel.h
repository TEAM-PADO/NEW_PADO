// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "FieldNotificationId.h"
#include "UI/Common/PDUserWidget.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "UI/NPC/Enum/PDTradeDragSource.h"
#include "PDTradeInventoryPanel.generated.h"

class UDragDropOperation;
class UPDInventoryCommandComponent;
class UPDInventoryComponent;
class UPDInventorySectionWidget;
class UPDInventorySlotGridWidget;
class UPDStashPageTabsWidget;
class UPDTradeViewModel;
class UScrollBox;
class USizeBox;
class UVerticalBox;
struct FPDItemContainerEntry;
struct FPDItemInstance;

DECLARE_MULTICAST_DELEGATE_TwoParams(FPDTradeStackChosen, FName /*StackId*/, int32 /*Quantity*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDTradeInventoryChanged, const UPDInventoryComponent& /*Inventory*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPDTradeSaleReturned, FName /*StackId*/);

/**
 * NPC 창 왼쪽 칸의 내 가방·배낭·창고다. 인벤토리 화면과 같은 칸·격자 위젯을 쓴다.
 * - 위는 가방(메고 있는 배낭 칸은 가방 격자에 줄로 이어 붙는다), 아래는 창고다. 배낭을 메어 가방 줄이 늘면 창고가
 *   아래로 밀린다. 가방 쪽은 왼쪽 칸 높이의
 *   TradeInventoryMaxHeightRatio(절반)까지만 커지고 넘치면 따로 스크롤된다. 창고는 남은 높이를 쓰며 따로 스크롤된다.
 * - 창고는 StashPageSize칸씩 탭으로 나눠 한 탭만 그린다(창고가 커지면 탭이 늘어난다). 창고 제목·탭 줄은 스크롤되지 않는다.
 * - 가방·창고 안에서, 그리고 가방↔창고로 끌어 놓으면 놓은 칸으로 실제로 옮긴다(인벤토리 화면과 같은 규칙: 빈 칸 이동,
 *   같은 아이템 합치기, 다른 아이템 자리 바꾸기). 창고 명령은 NPC 창을 쓰는 동안 서버가 받는다.
 * - 가운데 판매 칸에 끌어 놓거나 더블클릭하면 판매 칸에 올린다(OnStackChosen·판매용 끌기). 올린 수량은 빠져 보인다.
 * - 판매 칸에서 끈 것을 여기 놓으면 판매에서 빼고(OnSaleReturned), 다른 칸에 놓았으면 그 칸으로 옮긴다.
 * 칸 크기는 설정값에 가깝게 두고, 한 줄 칸 수를 늘려 칸 너비를 빈틈없이 채운다.
 */
UCLASS()
class PADO_API UPDTradeInventoryPanel : public UPDUserWidget, public IPDInventoryPresentationProvider
{
	GENERATED_BODY()

public:
	UPDTradeInventoryPanel(const FObjectInitializer& Initializer);
	virtual const TSoftObjectPtr<UPDInventoryPresentation>& GetInventoryPresentationOverride() const override { return InventoryPresentation; }
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Inventory Presentation")
	TSoftObjectPtr<UPDInventoryPresentation> InventoryPresentation;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> LayoutClass;
	/** 그릴 인벤토리다. 정하지 않으면 소유 플레이어의 몸에서 찾는다. */
	void SetInventory(UPDInventoryComponent* InInventory);
	UPDInventoryComponent* GetInventory() const { return Inventory.Get(); }

	/** 옮기기 명령을 보낼 컴포넌트다. 정하지 않으면 소유 플레이어의 것을 쓴다. */
	void SetCommands(UPDInventoryCommandComponent* InCommands);

	/** 판매 칸 상태를 읽을 뷰모델이다. 올린 수량만큼 가방·창고에서 빼고 그린다. */
	void SetTradeViewModel(UPDTradeViewModel* InModel);
	void SetDirectSelectionMode(bool bEnabled) { bDirectSelection = bEnabled; }

	/** 판매 목록에서 이 묶음을 가리키는 ID다. 같은 종류라도 묶음마다 다르다(아이템 고유 ID, 없으면 칸 번호). */
	static FName MakeStackId(const FPDItemInstance& Item, int32 SlotIndex, bool bStash = false);

	/** 아이템을 더블클릭했다(보이는 남은 수량). */
	FPDTradeStackChosen OnStackChosen;

	/** 인벤토리가 바뀌었다(처음 연결할 때도). NPC 창이 팔 수 있는 묶음 목록을 갱신한다. */
	FPDTradeInventoryChanged OnInventoryChanged;

	/** 판매 칸에서 끈 묶음을 여기 놓았다. NPC 창이 판매 목록에서 뺀다. */
	FPDTradeSaleReturned OnSaleReturned;

	/** 지금 그리는 칸 크기와 한 줄 칸 수다. 칸 너비에 맞추기 전에는 설정값이다. */
	float GetCellSize() const;
	int32 GetColumns() const;

	/** 창고 탭이다. 탭 수는 창고 칸 수 ÷ StashPageSize(올림)다. */
	int32 GetStashPage() const { return StashPage; }
	int32 GetStashPageCount() const;
	void SetStashPage(int32 Page);

	/** 판매 칸에 올라가 빠져 보이는 수량이다(칸 번호 → 수량). */
	const TMap<int32, int32>& GetReservedQuantities() const { return ReservedBag; }
	const TMap<int32, int32>& GetReservedStashQuantities() const { return ReservedStash; }

	/**
	 * 가방·창고 칸 사이의 옮기기 명령을 보낸다. 같은 칸이면 아무것도 하지 않고 참이다.
	 * 빈 칸이면 이동, 합칠 수 있으면 합치기, 아니면 자리 바꾸기다. 가방↔창고는 넣기·꺼내기다.
	 */
	bool SubmitMove(EPDTradeDragSource SourceArea, int32 SourceSlot, EPDTradeDragSource TargetArea, int32 TargetSlot);

	/** 가방·배낭 쪽과 창고 쪽의 보이는 영역이다(스크롤 칸). 배치 전에는 크기가 0이다. */
	const UWidget* GetInventoryArea() const;
	const UWidget* GetStashArea() const;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual bool NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;

private:
	bool bDirectSelection = false;
	UFUNCTION()
	void HandleInventoryChanged();
	void HandleTradeChanged(UObject* Object, UE::FieldNotification::FFieldId Field);
	void DrawGrids();
	void Bind(UPDInventoryComponent* InInventory);
	void Unbind();
	void UnbindTrade();
	/** 판매 칸에 올린 수량을 칸 번호로 다시 센다. 바뀌었으면 참이다. */
	bool UpdateReserved();
	/** 칸 크기를 설정값에 가깝게 두고 한 줄 칸 수로 칸 너비를 채운다. 패널 너비가 바뀔 때만 부른다. */
	void FitColumns(float PanelWidth);
	/** 가방·배낭 쪽 최대 높이를 왼쪽 칸 높이에 맞춘다. 높이가 바뀔 때만 부른다. */
	void FitInventoryHeight(float PanelHeight);
	/** 화면 위치 아래의 가방·창고 칸이다. 칸 밖이거나 스크롤에 가려진 칸이면 거짓이다. */
	bool FindSlotAt(const FVector2D& ScreenPosition, EPDTradeDragSource& OutArea, int32& OutSlot) const;
	const FPDItemContainerEntry* FindEntry(EPDTradeDragSource Area, int32 SlotIndex) const;
	/** 판매 목록의 묶음 ID로 지금 가방·창고에서 그 묶음을 찾는다. */
	bool FindStack(FName StackId, EPDTradeDragSource& OutArea, int32& OutSlot) const;
	UPDInventoryCommandComponent* FindCommands() const;
	UDragDropOperation* MakeDrag(const FPDItemInstance& Item, int32 SlotIndex, EPDTradeDragSource Area);
	UDragDropOperation* MakeBagDrag(const FPDItemInstance& Item, int32 SlotIndex);
	UDragDropOperation* MakeStashDrag(const FPDItemInstance& Item, int32 SlotIndex);
	void HandleBagDoubleClick(const FPDItemInstance& Item, int32 SlotIndex);
	void HandleStashDoubleClick(const FPDItemInstance& Item, int32 SlotIndex);

	TWeakObjectPtr<UPDInventoryComponent> Inventory;
	TWeakObjectPtr<UPDTradeViewModel> TradeModel;
	TWeakObjectPtr<UPDInventoryCommandComponent> Commands;
	TMap<int32, int32> ReservedBag;
	TMap<int32, int32> ReservedStash;
	int32 StashPage = 0;

	/** 칸 너비에 맞춘 칸 크기와 한 줄 칸 수다. 0이면 아직 맞추지 않았다. */
	float FittedCellSize = 0.0f;
	int32 FittedColumns = 0;
	float FittedPanelWidth = 0.0f;
	float FittedPanelHeight = 0.0f;

	/** 가방·배낭 쪽이다. 높이 상자(최대 높이) → 스크롤 → 가방 칸 묶음(배낭 칸 포함). */
	UPROPERTY(Transient)
	TObjectPtr<USizeBox> InventoryArea;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> InventoryScroll;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> Body;

	/** 창고 격자를 담는 스크롤이다. 창고 칸 묶음 안에서 탭 줄 아래 남은 높이를 쓴다. */
	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> StashScroll;

	UPROPERTY(Transient)
	TObjectPtr<class UPanelWidget> BagSection;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySlotGridWidget> BagGrid;

	UPROPERTY(Transient)
	TObjectPtr<class UPanelWidget> StashSection;
	UPROPERTY(Transient) TObjectPtr<class UCommonTextBlock> BagTitle;
	UPROPERTY(Transient) TObjectPtr<class UCommonTextBlock> StashTitle;

	UPROPERTY(Transient)
	TObjectPtr<UPDInventorySlotGridWidget> StashGrid;

	UPROPERTY(Transient)
	TObjectPtr<UPDStashPageTabsWidget> StashTabs;
};
