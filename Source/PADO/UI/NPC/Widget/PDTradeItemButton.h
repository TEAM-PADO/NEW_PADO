#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/NPC/Struct/PDTradeItem.h"
#include "PDTradeItemButton.generated.h"

class UImage;
class UCommonTextBlock;
class UBorder;
class USizeBox;

/** Compact, selectable CommonUI tile shared by shop offers and sale slots. */
UCLASS(Blueprintable)
class PADO_API UPDTradeItemButton : public UPDButtonBase
{
	GENERATED_BODY()
public:
	/** bPriceKnown이 거짓이면(거래 연결 전 미리보기) 가격 없이 수량만 보인다. */
	void SetEntry(const FPDTradeItem& Item, int32 Quantity, bool bSaleSlot = false, bool bPriceKnown = true);
	void SetEmptySlot();
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativePreConstruct() override;
	virtual void NativeOnSelected(bool bBroadcast) override;
	virtual void NativeOnDeselected(bool bBroadcast) override;
private:
	void RefreshEntry();
	UPROPERTY(Transient) FPDTradeItem Entry;
	int32 DisplayQuantity = 0;
	bool bEmptySlot = false;
	bool bSale = false;
	bool bPriceKnown = true;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> ItemImage;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> ItemName;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> ItemPrice;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UBorder> SelectionLine;
	UPROPERTY(Transient) TObjectPtr<USizeBox> TileSize;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<USizeBox> IconSize;
};
