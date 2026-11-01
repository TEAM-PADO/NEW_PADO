#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Components/EditableTextBox.h"
#include "UI/PDActivatableWidget.h"
#include "UI/NPC/Enum/PDServiceTab.h"
#include "UI/NPC/Enum/PDTradeMode.h"
#include "NPC/Service/Enum/PDShopTab.h"
#include "PADO/Inventory/PDItemContainer.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "PDNPCTradeWidget.generated.h"

class UPDInputKeyWidget;
class UPDInventorySlotGridWidget;
class UPDServiceViewModel;
class UPDServiceTradeBinding;
class APDServiceNPC;
class UDragDropOperation;
class UPDTradeDragDropOperation;
class UPDTradeViewModel;
class UPDButtonBase;
class UCommonButtonStyle;
class UVerticalBox;
class UHorizontalBox;
class UUniformGridPanel;
class USizeBox;
class UCommonTextBlock;
class UWidgetSwitcher;
class UImage;
class UUserWidget;
class UStringTable;
class UPDNPCPanel;

/** NPC trade shell. Inventory and quest owners can plug in their existing widgets. */
UCLASS(Blueprintable)
class PADO_API UPDNPCTradeWidget : public UPDActivatableWidget, public IPDInventoryPresentationProvider
{
	GENERATED_BODY()
public:
	virtual const TSoftObjectPtr<UPDInventoryPresentation>& GetInventoryPresentationOverride() const override { return InventoryPresentation; }
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Inventory Presentation")
	TSoftObjectPtr<UPDInventoryPresentation> InventoryPresentation;
	UPDNPCTradeWidget(const FObjectInitializer& Initializer);
	void BindNPCService(const APDServiceNPC& NPC);
	bool RefreshServiceTrade();
	virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC") TSubclassOf<UPDTradeViewModel> ViewModelClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC") TSubclassOf<UPDButtonBase> ButtonClass;
	/** NPC 화면에 쓰는 공통 패널과 버튼 스타일. WBP 기본값에서 교체할 수 있다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Style") TSubclassOf<UPDNPCPanel> NPCPanelClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Style") TSubclassOf<UCommonButtonStyle> NPCButtonStyle;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Style") TSubclassOf<UCommonButtonStyle> NPCPrimaryButtonStyle;
	/** 제작 화면의 고정 배치와 디자인을 소유하는 WBP. C++은 데이터와 동작만 연결한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> CraftViewClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> ShellViewClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> QuestViewClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> ResearchViewClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> ResearchTrackClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> ResearchStageRowClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> ListEntryClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> TextRowClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<class UPDTradeItemButton> TradeItemClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout", meta = (ClampMin = "1")) int32 OfferColumns = 4;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout", meta = (ClampMin = "1")) int32 FallbackInventoryColumns = 2;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout", meta = (ClampMin = "1")) int32 SaleVisibleRows = 3;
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
	/** NPC 대화 화면을 연다(인사·서비스 버튼·의뢰 버튼·닫기). 서비스 NPC는 이 화면에서 시작한다. Q·E로 탭에 들어간다. */
	UFUNCTION(BlueprintCallable) void ShowDialog();
	/** 대화 화면의 인사 대사다. */
	UFUNCTION(BlueprintCallable) void SetGreeting(FText InGreeting);
	/** 출격 준비 중이면 거래·제작·코어 제작·연구 버튼을 잠그고 대화 화면에 이유를 보인다(의뢰는 볼 수 있다). 창이 직접 정거장 상태를 확인한다. */
	void SetServiceLocked(bool bLocked);
	bool IsServiceLocked() const { return bServiceLocked; }
	bool IsDialogShown() const { return bDialogShown; }
	bool IsTabLocked(EPDServiceTab Tab) const;
	/** 거래 요청이나 NPC 서비스 요청을 기다리는 중이다. */
	bool IsBusy() const;
	/** 구매 목록 탭(무기·탄약·장비·소모품)을 고른다. 분류 없는 상점이면 무시한다. */
	void ShowShopTab(EPDShopTab Tab);
	EPDShopTab GetActiveShopTab() const { return ActiveShopTab; }
	/** 지금 구매 목록에 분류된 품목이 있어 탭 줄이 보이는지다. */
	bool HasShopTabs() const;
	/** 탭 설명이다. 거래 탭은 아이템을 고르기 전 설명 칸에, 제작·강화 탭은 준비 중 화면에 보인다. */
	void SetTabLines(EPDServiceTab Tab, TArray<FText> Lines);
	EPDServiceTab GetActiveTab() const { return ActiveTab; }
	/** 지금 그린 판매 칸 수다. 처음 3줄이고 마지막 줄까지 차면 한 줄씩 늘어난다. */
	int32 GetSaleSlotCount() const { return RenderedSaleSlots; }
	int32 GetSaleColumns() const;
	const TArray<EPDServiceTab>& GetServiceTabs() const { return ServiceTabs; }
	UFUNCTION(BlueprintCallable) void CloseScreen();
protected:
	virtual void NativeOnDeactivated() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual bool NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	virtual void NativeOnDragEnter(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	UFUNCTION(BlueprintImplementableEvent) void OnQuestTabRequested();
	UFUNCTION(BlueprintImplementableEvent) void OnPresentationChanged();
private:
	friend class FPDTradeInventoryVMDragTest;
	bool CanAcceptInventoryDrag(const UPDTradeDragDropOperation& Drag) const;
	void Render();
	void HandleStateChanged(UObject*, UE::FieldNotification::FFieldId);
	UCommonTextBlock* AddText(UVerticalBox* Parent, FText Label, bool bMuted = false, bool bTitle = false, FName Variant = NAME_None);
	UUserWidget* MountView(TObjectPtr<UUserWidget>& View, TSubclassOf<UUserWidget> Class);
	UPDButtonBase* AddListEntry(UVerticalBox* Parent, FText Label, FText Hint, TFunction<void()> Action, bool bLocked = false, bool bCompleted = false);
	void BuildInventoryFallback();
	void BuildItemLists();
	void ChangeQuantity(int32 Delta);
	bool IsMinimalBuyShown() const;
	void PreviewOffer(FName EntryId, class UPDTradeItemButton* Tile, bool bFromFocus = false);
	void PinOffer(FName EntryId, class UPDTradeItemButton* Tile);
	bool DismissOfferPreview();
	void RefreshOfferPreview();
	void PositionOfferPreview();
	void UpdateOfferPreviewHover();
	void UpdateTabSelection();
	void ApplyServiceTabs();
	struct FAuthoredTabSlot
	{
		FSlateChildSize Size;
		FMargin Padding;
		EHorizontalAlignment Horizontal = HAlign_Fill;
		EVerticalAlignment Vertical = VAlign_Fill;
	};
	TMap<FName, FAuthoredTabSlot> AuthoredTabSlots;
	/** 판매 줄마다 그릴 판매 칸 번호를 정한다(화면 전용). */
	void AssignSaleSlots();
	/** 화면 위치 아래의 판매 칸 번호다. 판매 칸 밖이면 INDEX_NONE이다. */
	int32 FindSaleSlotAt(const FVector2D& ScreenPosition) const;
	UDragDropOperation* MakeSaleDrag(const FPDItemInstance& Item, int32 SaleSlot);
	void HandleSaleClick(const FPDItemInstance& Item, int32 SaleSlot);
	void HandleSaleDoubleClick(const FPDItemInstance& Item, int32 SaleSlot);
	void BuildPendingPage();
	void BuildCraftPage();
	void UpdateArtisanLayout();
	void StartArtisanCamera(const APDServiceNPC& NPC);
	void StopArtisanCamera();
	UFUNCTION() void HandleCraftQuantityCommitted(const FText& Text, ETextCommit::Type CommitMethod);
	void BuildQuestPage();
	void BuildResearchPage();
	FName SelectedServiceQuest;
	FGameplayTag SelectedCraftItem;
	int32 CraftQuantity = 1;
	int32 CraftMaximum = 0;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> CraftView;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> QuestView;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> ResearchView;
	UPROPERTY(Transient) TArray<TObjectPtr<UPDButtonBase>> DesignerDialogButtons;
	UPROPERTY(Transient) TObjectPtr<USizeBox> DialogSize;
	UPROPERTY(Transient) TObjectPtr<USizeBox> ServiceSize;
	UPROPERTY(Transient) TObjectPtr<USizeBox> TradeSize;
	UPROPERTY(Transient) TObjectPtr<UUniformGridPanel> InventoryGrid;
	bool bArtisanLayout = false;
	TWeakObjectPtr<class ACameraActor> ArtisanCamera;
	TWeakObjectPtr<class AActor> PreviousViewTarget;
	TWeakObjectPtr<class APlayerController> ArtisanCameraController;
	UPROPERTY(Transient) TObjectPtr<class UImage> ScreenShade;
	UPROPERTY(Transient) TObjectPtr<class USizeBox> ScreenSize;
	UPROPERTY(Transient) TObjectPtr<class UBorder> ScreenBorder;
	UPROPERTY(Transient) TObjectPtr<class UOverlaySlot> ScreenScaleSlot;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> CloseHint;
	UPROPERTY(Transient) TSubclassOf<class UCommonButtonStyle> OriginalButtonStyle;
	FName SelectedResearch;
	int32 SelectedResearchStage = 0;
	bool bResearchFollowNext = true;
	UPROPERTY(Transient) TObjectPtr<UWidget> ResearchFocusTarget;
	int64 ResearchProgressRevision = -1;
	int64 ResearchInventoryRevision = -1;
	FName ConfirmResearch;
	UPDButtonBase* FindTabButton(EPDServiceTab Tab) const;
	TWeakObjectPtr<UPDButtonBase> BoundQuestAction;
	TWeakObjectPtr<UPDButtonBase> BoundResearchPurchase;
	TWeakObjectPtr<UPDButtonBase> BoundResearchCancel;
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
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> ShopTabRow;
	UPROPERTY(Transient) TArray<TObjectPtr<UPDButtonBase>> ShopTabButtons;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> ShopEmptyText;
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
	/** 아직 연결하지 않은 탭(제작·코어 제작·연구)의 화면이다. */
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> PendingPage;
	/** NPC 대화 화면이다. 인사, 준비 중 안내, 탭과 같은 순서의 버튼(끝은 닫기). */
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> DialogPage;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> GreetingText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> DialogLockText;
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> DialogButtonRow;
	UPROPERTY(Transient) TArray<TObjectPtr<UPDButtonBase>> DialogButtons;
	/** 상태 줄 오른쪽의 다시 시도 버튼이다. 서비스 요청에 응답이 없을 때만 보인다. */
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> RetryButton;
	/** 가장 최근 거래의 파일 저장 상태 줄과 저장 다시 시도 버튼(거래 다시 보내기 RetryButton과 별개). */
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SaveLabel;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> SaveRetryButton;
	/** 서비스 요청 결과 문구를 주는 뷰모델이다(로컬 플레이어 공용). */
	UPROPERTY(Transient) TObjectPtr<UPDServiceViewModel> ServiceViewModel;
	UPROPERTY(Transient) TObjectPtr<UPDServiceTradeBinding> ServiceBinding;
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
	EPDShopTab ActiveShopTab = EPDShopTab::Other;
	EPDShopTab RenderedShopTab = EPDShopTab::Other;
	/** 격자의 칸 순서 → 스냅샷 구매 품목 번호(탭으로 거른 뒤의 대응)다. */
	TArray<int32> RenderedOfferIndices;
	bool bReconcilingShopSelection = false;
	TArray<EPDServiceTab> ServiceTabs = {EPDServiceTab::Trade, EPDServiceTab::Quest};
	EPDServiceTab ActiveTab = EPDServiceTab::Trade;
	TMap<EPDServiceTab, TArray<FText>> TabLines;
	FText ServiceTitle;
	FText Greeting;
	bool bDialogShown = false;
	bool bServiceLocked = false;
	bool bShowInventoryInBuy = false;
	FName PreviewOfferId;
	TWeakObjectPtr<class UPDTradeItemButton> PreviewOfferTile;
	bool bOfferPinned = false;
	bool bOfferPreviewFromFocus = false;
	double PreviewLeaveTime = 0.;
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
