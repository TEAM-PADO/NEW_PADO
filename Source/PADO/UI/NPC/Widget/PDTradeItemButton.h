#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDUIAccentMotion.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUIChrome.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "UI/NPC/Struct/PDTradeItem.h"
#include "PDTradeItemButton.generated.h"

class UImage;
class UCommonTextBlock;
class UBorder;
class USizeBox;
class UPDInventoryItemWidget;

/** Compact, selectable CommonUI tile shared by shop offers and sale slots. */
UCLASS(Blueprintable)
class PADO_API UPDTradeItemButton : public UPDButtonBase, public IPDInventoryPresentationProvider
{
	GENERATED_BODY()
public:
	UPDTradeItemButton(const FObjectInitializer& ObjectInitializer);
	UPROPERTY(EditDefaultsOnly, Category="PADO|UI|Appearance", meta=(ClampMin="0",ClampMax="1"))
	float LockedIconOpacity = .42f;
	virtual const TSoftObjectPtr<UPDInventoryPresentation>& GetInventoryPresentationOverride() const override { return InventoryPresentation; }
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Inventory Presentation")
	TSoftObjectPtr<UPDInventoryPresentation> InventoryPresentation;
	/** bPriceKnown이 거짓이면(거래 연결 전 미리보기) 가격 없이 수량만 보인다. */
	void SetEntry(const FPDTradeItem& Item, int32 Quantity, bool bSaleSlot = false, bool bPriceKnown = true);
	void SetEmptySlot();
	/** Shop tiles show their thumbnail and price; a missing thumbnail retains a readable name. */
	void SetCatalogOffer(const FPDTradeItem& Offer);
protected:
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	FPDUIChromeBindings OfferAppearance;

	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativePreConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnSelected(bool bBroadcast) override;
	virtual void NativeOnDeselected(bool bBroadcast) override;
	virtual void NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& Event) override;
private:
	void RefreshEntry();
	UPROPERTY(Transient) FPDTradeItem Entry;
	int32 DisplayQuantity = 0;
	bool bEmptySlot = false;
	bool bSale = false;
	bool bPriceKnown = true;
	bool bMinimalOffer = false;
	FPDUIAccentMotion CatalogAccent;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> ItemImage;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> ItemName;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> ItemFallbackName;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> ItemPrice;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UBorder> SelectionLine;
	UPROPERTY(Transient) TObjectPtr<USizeBox> TileSize;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<USizeBox> IconSize;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPDInventoryItemWidget> ItemVisual;
	TOptional<float> AuthoredIconOpacity;
};
