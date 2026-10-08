#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "UI/NPC/Enum/PDTradeMode.h"
#include "PDNPCTradeWidget.generated.h"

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
	UFUNCTION(BlueprintCallable) void ShowTradeTab();
	UFUNCTION(BlueprintCallable) void ShowQuestTab();
	UFUNCTION(BlueprintCallable) void CloseScreen();
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual bool NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	UFUNCTION(BlueprintImplementableEvent) void OnQuestTabRequested();
	UFUNCTION(BlueprintImplementableEvent) void OnPresentationChanged();
private:
	void Render();
	void HandleStateChanged(UObject*, UE::FieldNotification::FFieldId);
	UCommonTextBlock* AddText(UVerticalBox* Parent, FText Label, bool bMuted = false, bool bTitle = false);
	UPDButtonBase* AddButton(UHorizontalBox* Parent, const TCHAR* Key, TFunction<void()> Action);
	void BuildInventoryFallback();
	void BuildItemLists();
	void ChangeQuantity(int32 Delta);
	void UpdateTabSelection();
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> InventoryFallback;
	UPROPERTY(Transient) TObjectPtr<USizeBox> InventoryHost;
	UPROPERTY(Transient) TObjectPtr<USizeBox> QuestHost;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> QuestFallback;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> InventoryWidget;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> QuestWidget;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> ServiceSwitcher;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> TradeSwitcher;
	UPROPERTY(Transient) TObjectPtr<UUniformGridPanel> OfferGrid;
	UPROPERTY(Transient) TObjectPtr<UUniformGridPanel> SaleGrid;
	UPROPERTY(Transient) TObjectPtr<UImage> SelectedImage;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SelectedName;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SelectedDescription;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> QuantityText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> QuantityLabel;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> TotalText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> CreditsText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> ShopNameText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> StatusLabel;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> TradeTab;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> QuestTab;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> BuyTab;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> SellTab;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> MinusButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> PlusButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> RemoveButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> ConfirmButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> ResetButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> CloseButton;
	FName SelectedSaleId;
	int64 RenderedSnapshotRevision = -1;
	FName RenderedShopId;
	EPDTradeMode RenderedMode = EPDTradeMode::Buy;
	bool bQuestTab = false;
};
