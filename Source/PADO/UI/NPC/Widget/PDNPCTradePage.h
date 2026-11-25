#pragma once

#include "CoreMinimal.h"
#include "Inventory/PDItemContainer.h"
#include "NPC/Service/Enum/PDShopTab.h"
#include "UI/NPC/Enum/PDTradeMode.h"
#include "UObject/Object.h"
#include "PDNPCTradePage.generated.h"

class UPDNPCTradeWidget;
class UPDInventorySlotGridWidget;
class UPDButtonBase;
class UPDTradeDragDropOperation;
class UPDTradeItemButton;
class UCommonButtonStyle;
class UCommonTextBlock;
class UDragDropOperation;
class UHorizontalBox;
class UImage;
class USizeBox;
class UUniformGridPanel;
class UUserWidget;
class UVerticalBox;
class UWidget;
class UWidgetSwitcher;
class SWidget;
class FDragDropEvent;
struct FPointerEvent;
struct FPDTradeSnapshot;

/** Owns the catalog, sale grid and offer preview inside the authored NPC shell. */
UCLASS()
class UPDNPCTradePage : public UObject
{
	GENERATED_BODY()

public:
	bool BindLayout(bool bBind);
	void OnConstruct();
	void Refresh();
	void ResetPreview();
	void ResetOfferTiles();
	void ReleaseOfferTileSlateResources();
	void SetInventoryWidget(UUserWidget* Widget);
	bool RegisterSale(FName StackId, int32 Quantity = 1);
	bool SellFromInventory(FName StackId, int32 Quantity, int32 TargetSlot);
	bool ReturnSaleToInventory(FName StackId);
	bool MoveSaleSlot(FName StackId, int32 TargetSlot);
	bool CanAcceptInventoryDrag(const UPDTradeDragDropOperation& Drag) const;
	void OnDragEnter(UDragDropOperation* Operation);
	TOptional<bool> OnDrop(const FDragDropEvent& Event, UDragDropOperation* Operation);
	void OnPreviewMouseButtonDown(const FPointerEvent& Event);
	void ShowShopTab(EPDShopTab Tab);
	bool HasShopTabs() const;
	EPDShopTab GetActiveShopTab() const { return ActiveShopTab; }
	int32 GetSaleSlotCount() const { return RenderedSaleSlots; }
	int32 GetSaleColumns() const;
	bool IsMinimalBuyShown() const;
	bool HasOfferPreview() const { return !PreviewOfferId.IsNone(); }
	bool DismissOfferPreview();
	void UpdateOfferPreviewHover();
	void UpdateSaleGridSize();
	void UpdateOfferGridSize();
	UWidget* GetFocusTarget() const;

private:
	UPDNPCTradeWidget& Screen() const;
	void BuildInventoryFallback();
	void BuildItemLists();
	void ReconcileOfferTiles(const FPDTradeSnapshot& Snapshot, bool bHasTabs);
	void UpdatePurchaseButtonStyle(bool bSelling);
	void ChangeQuantity(int32 Delta);
	void UpdateTabSelection();
	void PreviewOffer(FName EntryId, UPDTradeItemButton* Tile, bool bFromFocus = false);
	void PinOffer(FName EntryId, UPDTradeItemButton* Tile);
	void RefreshOfferPreview();
	void PositionOfferPreview();
	void AssignSaleSlots();
	int32 FindSaleSlotAt(const FVector2D& ScreenPosition) const;
	UDragDropOperation* MakeSaleDrag(const FPDItemInstance& Item, int32 SaleSlot);
	void HandleSaleClick(const FPDItemInstance& Item, int32 SaleSlot);
	void HandleSaleDoubleClick(const FPDItemInstance& Item, int32 SaleSlot);

	UPROPERTY(Transient) TObjectPtr<UUniformGridPanel> InventoryGrid;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> InventoryFallback;
	UPROPERTY(Transient) TObjectPtr<USizeBox> InventoryHost;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> DetailColumn;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> InventoryWidget;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> TradeSwitcher;
	UPROPERTY(Transient) TObjectPtr<UUniformGridPanel> OfferGrid;
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> ShopTabRow;
	UPROPERTY(Transient) TArray<TObjectPtr<UPDButtonBase>> ShopTabButtons;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> ShopEmptyText;
	UPROPERTY(Transient) TObjectPtr<UPDInventorySlotGridWidget> SaleGrid;
	UPROPERTY(Transient) TObjectPtr<UImage> SelectedImage;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SelectedName;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SelectedDescription;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> QuantityText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> QuantityLabel;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> TotalText;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> BuyTab;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> SellTab;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> MinusButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> PlusButton;
	UPROPERTY(Transient) TObjectPtr<USizeBox> SaleHost;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> ConfirmButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> ResetButton;
	bool bUsingPurchaseButtonStyle = false;
	FName SelectedSaleId;
	int64 RenderedSnapshotRevision = -1;
	FName RenderedShopId;
	EPDTradeMode RenderedMode = EPDTradeMode::Buy;
	EPDShopTab ActiveShopTab = EPDShopTab::Other;
	EPDShopTab RenderedShopTab = EPDShopTab::Other;
	TArray<int32> RenderedOfferIndices;
	/** Entry IDs are unique within RenderedShopId. Detached tiles keep their built Slate tree while the shop is open. */
	UPROPERTY(Transient) TMap<FName, TObjectPtr<UPDTradeItemButton>> OfferTiles;
	TMap<UPDTradeItemButton*, TSharedPtr<SWidget>> DetachedOfferSlate;
	bool bReconcilingShopSelection = false;
	bool bShowInventoryInBuy = false;
	FName PreviewOfferId;
	TWeakObjectPtr<class UPDTradeItemButton> PreviewOfferTile;
	bool bOfferPinned = false;
	bool bOfferPreviewFromFocus = false;
	double PreviewLeaveTime = 0.;
	TMap<FName, int32> SaleSlots;
	int32 SaleColumns = 0;
	float SaleCellSize = 0.f;
	float SaleFittedWidth = 0.f;
	UPROPERTY(Transient) TArray<FPDItemContainerEntry> RenderedSaleEntries;
	float RenderedSaleCellSize = -1.f;
	int32 RenderedSaleSlots = 0;
};
