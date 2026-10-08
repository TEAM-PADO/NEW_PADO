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
	void SetEntry(const FPDTradeItem& Item, int32 Quantity, bool bSaleSlot = false);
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
	UPROPERTY(Transient) TObjectPtr<UImage> ItemImage;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> ItemName;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> ItemPrice;
	UPROPERTY(Transient) TObjectPtr<UBorder> SelectionLine;
	UPROPERTY(Transient) TObjectPtr<USizeBox> TileSize;
	UPROPERTY(Transient) TObjectPtr<USizeBox> IconSize;
};
