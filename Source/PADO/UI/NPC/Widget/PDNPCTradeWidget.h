#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Components/EditableTextBox.h"
#include "UI/Common/PDUIChrome.h"
#include "UI/PDActivatableWidget.h"
#include "UI/NPC/Enum/PDServiceTab.h"
#include "UI/NPC/Widget/PDNPCConversationCamera.h"
#include "UI/NPC/Widget/PDNPCMenuBookmark.h"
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
class UPDNPCServicePage;
class UPDNPCTradePage;
class UPDNPCQuestPage;
class UPDNPCResearchPage;
class UPDNPCCraftPage;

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
	FPDNPCMenuBookmark CaptureMenuBookmark() const;
	void RestoreMenuBookmark(const FPDNPCMenuBookmark& Bookmark);
	void AcknowledgeQuestCompletion();
	virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC") TSubclassOf<UPDTradeViewModel> ViewModelClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC") TSubclassOf<UPDButtonBase> ButtonClass;
	/** Roles for widgets in ShellViewClass, authored separately on each screen WBP. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	FPDUIChromeBindings PurchaseAppearance;
	/** The shared action can have a purchase-only preset; sale keeps the Designer style. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	EPDUIChromeButton PurchaseConfirmStyle = EPDUIChromeButton::None;
	/** 제작 화면의 고정 배치와 디자인을 소유하는 WBP. C++은 데이터와 동작만 연결한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> CraftViewClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> ShellViewClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> QuestViewClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> ResearchViewClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> ResearchTrackClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> ResearchStageRowClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> ListEntryClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> TextRowClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<class UPDNPCServiceItemWidget> ServiceItemClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<class UPDTradeItemButton> TradeItemClass;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout", meta = (ClampMin = "1")) int32 OfferColumns = 4;
	/** Responsive catalog column cap; individual station WBPs choose their visual density. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout", meta = (ClampMin = "2", ClampMax = "5")) int32 MaxOfferColumns = 5;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout", meta = (ClampMin = "1")) int32 FallbackInventoryColumns = 2;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout", meta = (ClampMin = "1")) int32 SaleVisibleRows = 3;
	/** The WBP decides whether the pinned detail repeats the large item image. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") bool bShowLargeDetailIcon = true;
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
	EPDShopTab GetActiveShopTab() const;
	/** 지금 구매 목록에 분류된 품목이 있어 탭 줄이 보이는지다. */
	bool HasShopTabs() const;
	/** 탭 설명이다. 거래 탭은 아이템을 고르기 전 설명 칸에, 제작·강화 탭은 준비 중 화면에 보인다. */
	void SetTabLines(EPDServiceTab Tab, TArray<FText> Lines);
	EPDServiceTab GetActiveTab() const { return ActiveTab; }
	/** 지금 그린 판매 칸 수다. 처음 3줄이고 마지막 줄까지 차면 한 줄씩 늘어난다. */
	int32 GetSaleSlotCount() const;
	int32 GetSaleColumns() const;
	const TArray<EPDServiceTab>& GetServiceTabs() const { return ServiceTabs; }
	UFUNCTION(BlueprintCallable) void CloseScreen();
protected:
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual bool HandleScreenBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual bool NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	virtual void NativeOnDragEnter(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	UFUNCTION(BlueprintImplementableEvent) void OnQuestTabRequested();
	UFUNCTION(BlueprintImplementableEvent) void OnPresentationChanged();
private:
	void InitializeJournalFeedback();
	void ShutdownJournalFeedback();
	void HandleJournalFeedback(const struct FPDQuestFeedback& Feedback);
	TWeakObjectPtr<class UPDJournalViewModel> JournalModel;
	FDelegateHandle JournalFeedbackHandle;
	friend class FPDTradeInventoryVMDragTest;
	friend class UPDNPCServicePage;
	friend class UPDNPCTradePage;
	UPROPERTY(Transient) TObjectPtr<UPDNPCTradePage> TradePage;
	bool CanAcceptInventoryDrag(const UPDTradeDragDropOperation& Drag) const;
	void Render();
	void HandleStateChanged(UObject*, UE::FieldNotification::FFieldId);
	UCommonTextBlock* AddText(UVerticalBox* Parent, FText Label, bool bMuted = false, bool bTitle = false, FName Variant = NAME_None);
	void UpdateTabSelection();
	void BindStationNavigation();
	void SwitchStationNPC(FName NpcId);
	void ApplyServiceTabs();
	struct FAuthoredTabSlot
	{
		FSlateChildSize Size;
		FMargin Padding;
		EHorizontalAlignment Horizontal = HAlign_Fill;
		EVerticalAlignment Vertical = VAlign_Fill;
	};
	TMap<FName, FAuthoredTabSlot> AuthoredTabSlots;
	void BuildPendingPage();
	void UpdateArtisanLayout();
	UPROPERTY(Transient) TObjectPtr<UPDNPCCraftPage> CraftPage;
	UPROPERTY(Transient) TObjectPtr<UPDNPCQuestPage> ServiceQuestPage;
	UPROPERTY(Transient) TObjectPtr<UPDNPCResearchPage> ResearchPage;
	UPROPERTY(Transient) TArray<TObjectPtr<UPDButtonBase>> DesignerDialogButtons;
	UPROPERTY(Transient) TObjectPtr<USizeBox> DialogSize;
	UPROPERTY(Transient) TObjectPtr<USizeBox> ServiceSize;
	UPROPERTY(Transient) TObjectPtr<USizeBox> TradeSize;
	bool bArtisanLayout = false;
	FPDNPCConversationCamera ConversationCamera;
	TWeakObjectPtr<const APDServiceNPC> PendingConversationNPC;
	UPROPERTY(Transient) TObjectPtr<class UImage> ScreenShade;
	UPROPERTY(Transient) TObjectPtr<class USizeBox> ScreenSize;
	UPROPERTY(Transient) TObjectPtr<class UBorder> ScreenBorder;
	UPROPERTY(Transient) TObjectPtr<class UOverlaySlot> ScreenScaleSlot;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> CloseHint;
	UPROPERTY(Transient) TSubclassOf<class UCommonButtonStyle> OriginalButtonStyle;
	UPDButtonBase* FindTabButton(EPDServiceTab Tab) const;
	UPROPERTY(Transient) TObjectPtr<USizeBox> QuestHost;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> QuestFallback;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> QuestWidget;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> ServiceSwitcher;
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
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> CloseButton;
	TArray<EPDServiceTab> ServiceTabs = {EPDServiceTab::Trade, EPDServiceTab::Quest};
	EPDServiceTab ActiveTab = EPDServiceTab::Trade;
	TMap<EPDServiceTab, TArray<FText>> TabLines;
	FText ServiceTitle;
	FText Greeting;
	bool bDialogShown = false;
	bool bServiceLocked = false;
};
