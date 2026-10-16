#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "UI/NPC/Enum/PDServiceTab.h"
#include "UI/NPC/Enum/PDTradeMode.h"
#include "PADO/Inventory/PDItemContainer.h"
#include "PDNPCTradeWidget.generated.h"

class UPDInputKeyWidget;
class UPDInventorySlotGridWidget;
class UDragDropOperation;
class UPDTradeViewModel;
class UPDButtonBase;
class UVerticalBox;
class UHorizontalBox;
class UUniformGridPanel;
class USizeBox;
class UCommonTextBlock;
class UWidgetSwitcher;
class UImage;
class UUserWidget;
class UStringTable;

/** NPC trade shell. Inventory and quest owners can plug in their existing widgets. */
UCLASS(Blueprintable)
class PADO_API UPDNPCTradeWidget : public UPDActivatableWidget
{
	GENERATED_BODY()
public:
	UPDNPCTradeWidget(const FObjectInitializer& Initializer);
	virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC") TSubclassOf<UPDTradeViewModel> ViewModelClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC") TSubclassOf<UPDButtonBase> ButtonClass;
	UPROPERTY(BlueprintReadOnly, Transient, Category = "PADO|NPC") TObjectPtr<UPDTradeViewModel> ViewModel;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC") FVector2D WindowDimensions = FVector2D(1560, 860);
	/** Hard reference keeps localized trade text reachable by the cooker through the WBP. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC") TObjectPtr<UStringTable> TradeTextTable;
	UFUNCTION(BlueprintCallable) void SetInventoryWidget(UUserWidget* Widget);
	UFUNCTION(BlueprintCallable) void SetQuestWidget(UUserWidget* Widget);
	UFUNCTION(BlueprintCallable) bool RegisterSale(FName StackId, int32 Quantity = 1);
	/** 인벤토리 칸에서 끌어 놓거나 더블클릭한 묶음을 판매 칸에 올린다. 거래 탭·판매로 바꾸고, 이미 올렸으면 남은 수량만 더한다. */
	UFUNCTION(BlueprintCallable) bool SellFromInventory(FName StackId, int32 Quantity, int32 TargetSlot = -1);
	/** 판매 목록에서 빼 가방으로 돌린다(판매 칸을 가방에 끌어 놓기·더블클릭). */
	UFUNCTION(BlueprintCallable) bool ReturnSaleToInventory(FName StackId);
	/** 판매 칸 자리를 옮긴다. 다른 묶음이 있으면 서로 바꾼다. */
	UFUNCTION(BlueprintCallable) bool MoveSaleSlot(FName StackId, int32 TargetSlot);
	UFUNCTION(BlueprintCallable) void ShowTradeTab();
	UFUNCTION(BlueprintCallable) void ShowQuestTab();
	/** 보일 탭과 순서다. 기본은 거래·의뢰(테스트 NPC)이고, 탭이 하나면 탭 줄을 숨긴다. 첫 탭을 연다. */
	UFUNCTION(BlueprintCallable) void SetServiceTabs(const TArray<EPDServiceTab>& Tabs);
	UFUNCTION(BlueprintCallable) void ShowServiceTab(EPDServiceTab Tab);
	/** 보이는 탭 사이를 옮긴다(이전 -1, 다음 +1). 끝에서는 반대쪽 끝으로 돈다. Q·E 키가 쓴다. */
	UFUNCTION(BlueprintCallable) void MoveServiceTab(int32 Step);
	/** 상점 정보가 오기 전 제목이다(NPC 이름). */
	UFUNCTION(BlueprintCallable) void SetServiceTitle(FText Title);
	/** 탭 설명이다. 거래 탭은 아이템을 고르기 전 설명 칸에, 제작·강화 탭은 준비 중 화면에 보인다. */
	void SetTabLines(EPDServiceTab Tab, TArray<FText> Lines);
	EPDServiceTab GetActiveTab() const { return ActiveTab; }
	/** 지금 그린 판매 칸 수다. 처음 3줄이고 마지막 줄까지 차면 한 줄씩 늘어난다. */
	int32 GetSaleSlotCount() const { return RenderedSaleSlots; }
	int32 GetSaleColumns() const;
	const TArray<EPDServiceTab>& GetServiceTabs() const { return ServiceTabs; }
	UFUNCTION(BlueprintCallable) void CloseScreen();
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual bool NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	virtual void NativeOnDragEnter(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	UFUNCTION(BlueprintImplementableEvent) void OnQuestTabRequested();
	UFUNCTION(BlueprintImplementableEvent) void OnPresentationChanged();
private:
	void Render();
	void HandleStateChanged(UObject*, UE::FieldNotification::FFieldId);
	UCommonTextBlock* MakeText(FText Label, bool bMuted, bool bTitle);
	UCommonTextBlock* AddText(UVerticalBox* Parent, FText Label, bool bMuted = false, bool bTitle = false);
	UPDButtonBase* AddButton(UHorizontalBox* Parent, const TCHAR* Key, TFunction<void()> Action);
	void BuildInventoryFallback();
	void BuildItemLists();
	void ChangeQuantity(int32 Delta);
	void UpdateTabSelection();
	void ApplyServiceTabs();
	/** 판매 줄마다 그릴 판매 칸 번호를 정한다(화면 전용). */
	void AssignSaleSlots();
	/** 화면 위치 아래의 판매 칸 번호다. 판매 칸 밖이면 INDEX_NONE이다. */
	int32 FindSaleSlotAt(const FVector2D& ScreenPosition) const;
	UDragDropOperation* MakeSaleDrag(const FPDItemInstance& Item, int32 SaleSlot);
	void HandleSaleClick(const FPDItemInstance& Item, int32 SaleSlot);
	void HandleSaleDoubleClick(const FPDItemInstance& Item, int32 SaleSlot);
	void BuildPendingPage();
	UPDButtonBase* FindTabButton(EPDServiceTab Tab) const;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> InventoryFallback;
	UPROPERTY(Transient) TObjectPtr<USizeBox> InventoryHost;
	/** 가운데 상세 칸이다. 인벤토리에서 끈 묶음을 여기 놓아도 판매 칸에 올린다. */
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> DetailColumn;
	UPROPERTY(Transient) TObjectPtr<USizeBox> QuestHost;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> QuestFallback;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> InventoryWidget;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> QuestWidget;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> ServiceSwitcher;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> TradeSwitcher;
	UPROPERTY(Transient) TObjectPtr<UUniformGridPanel> OfferGrid;
	/** 판매 칸이다. 가방과 같은 인벤토리 격자·타일로 그린다. */
	UPROPERTY(Transient) TObjectPtr<UPDInventorySlotGridWidget> SaleGrid;
	UPROPERTY(Transient) TObjectPtr<UImage> SelectedImage;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SelectedName;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SelectedDescription;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> QuantityText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> QuantityLabel;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> TotalText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> CreditsText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> ShopNameText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> StatusLabel;
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> TabRow;
	/** 탭 줄 양끝의 이전·다음 탭 키 안내다. */
	UPROPERTY(Transient) TObjectPtr<UPDInputKeyWidget> PreviousTabHint;
	UPROPERTY(Transient) TObjectPtr<UPDInputKeyWidget> NextTabHint;
	/** EPDServiceTab 순서대로 만든 탭 버튼이다. 보일 탭만 탭 줄에 붙인다. */
	UPROPERTY(Transient) TArray<TObjectPtr<UPDButtonBase>> TabButtons;
	/** 아직 연결하지 않은 탭(제작·코어 제작·강화)의 화면이다. */
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> PendingPage;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> BuyTab;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> SellTab;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> MinusButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> PlusButton;
	/** 판매 칸을 담는 상자다. 높이는 처음 보이는 줄 수(SaleVisibleRows)만큼이고 넘치면 스크롤한다. */
	UPROPERTY(Transient) TObjectPtr<USizeBox> SaleHost;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> ConfirmButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> ResetButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> CloseButton;
	FName SelectedSaleId;
	int64 RenderedSnapshotRevision = -1;
	FName RenderedShopId;
	EPDTradeMode RenderedMode = EPDTradeMode::Buy;
	TArray<EPDServiceTab> ServiceTabs = {EPDServiceTab::Trade, EPDServiceTab::Quest};
	EPDServiceTab ActiveTab = EPDServiceTab::Trade;
	TMap<EPDServiceTab, TArray<FText>> TabLines;
	FText ServiceTitle;
	/** 판매 줄(묶음 ID) → 판매 칸 번호다. 놓은 칸을 지킨다. */
	TMap<FName, int32> SaleSlots;
	/** 판매 칸 격자 크기다. 가운데 칸 너비에 맞춘다(0이면 아직 맞추지 않음). */
	int32 SaleColumns = 0;
	float SaleCellSize = 0.f;
	float SaleFittedWidth = 0.f;
	/** 마지막으로 그린 판매 칸 내용이다. 같으면 타일을 다시 만들지 않는다. */
	UPROPERTY(Transient) TArray<FPDItemContainerEntry> RenderedSaleEntries;
	float RenderedSaleCellSize = -1.f;
	int32 RenderedSaleSlots = 0;
};
