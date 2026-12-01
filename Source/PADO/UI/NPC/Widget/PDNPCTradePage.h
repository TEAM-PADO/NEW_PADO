#pragma once

#include "CoreMinimal.h"
#include "NPC/Service/Enum/PDShopTab.h"
#include "UObject/Object.h"
#include "PDNPCTradePage.generated.h"

class UPDNPCTradeWidget;
class UPDButtonBase;
class UPDTradeItemButton;
class UCommonTextBlock;
class UHorizontalBox;
class UImage;
class USizeBox;
class UUniformGridPanel;
class UUserWidget;
class UWidget;
class SWidget;
struct FPointerEvent;
struct FPDTradeSnapshot;

/** Owns the catalog and offer preview inside the authored NPC shell. */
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
	void OnPreviewMouseButtonDown(const FPointerEvent& Event);
	void ShowShopTab(EPDShopTab Tab);
	bool HasShopTabs() const;
	EPDShopTab GetActiveShopTab() const { return ActiveShopTab; }
	bool IsMinimalBuyShown() const;
	bool HasOfferPreview() const { return !PreviewOfferId.IsNone(); }
	bool DismissOfferPreview();
	void UpdateOfferPreviewHover();
	void UpdateOfferGridSize();
	UWidget* GetFocusTarget() const;

private:
	UPDNPCTradeWidget& Screen() const;
	void BuildItemLists();
	void ReconcileOfferTiles(const FPDTradeSnapshot& Snapshot, bool bHasTabs);
	void ApplyPurchaseButtonStyle();
	void ChangeQuantity(int32 Delta);
	void UpdateTabSelection();
	void PreviewOffer(FName EntryId, UPDTradeItemButton* Tile, bool bFromFocus = false);
	void PinOffer(FName EntryId, UPDTradeItemButton* Tile);
	void RefreshOfferPreview();
	void PositionOfferPreview();

	UPROPERTY(Transient) TObjectPtr<UUniformGridPanel> OfferGrid;
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> ShopTabRow;
	UPROPERTY(Transient) TArray<TObjectPtr<UPDButtonBase>> ShopTabButtons;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> ShopEmptyText;
	UPROPERTY(Transient) TObjectPtr<UImage> SelectedImage;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SelectedName;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SelectedDescription;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> QuantityText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> QuantityLabel;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> TotalText;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> MinusButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> PlusButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> ConfirmButton;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> ResetButton;
	int64 RenderedSnapshotRevision = -1;
	FName RenderedShopId;
	EPDShopTab ActiveShopTab = EPDShopTab::Other;
	EPDShopTab RenderedShopTab = EPDShopTab::Other;
	TArray<int32> RenderedOfferIndices;
	/** Entry IDs are unique within RenderedShopId. Detached tiles keep their built Slate tree while the shop is open. */
	UPROPERTY(Transient) TMap<FName, TObjectPtr<UPDTradeItemButton>> OfferTiles;
	TMap<UPDTradeItemButton*, TSharedPtr<SWidget>> DetachedOfferSlate;
	bool bReconcilingShopSelection = false;
	FName PreviewOfferId;
	TWeakObjectPtr<class UPDTradeItemButton> PreviewOfferTile;
	bool bOfferPinned = false;
	bool bOfferPreviewFromFocus = false;
	double PreviewLeaveTime = 0.;
};
