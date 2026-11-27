#pragma once

#include "GameplayTagContainer.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "PDNPCServiceItemWidget.generated.h"

class UPDInventoryItemWidget;
class UPDItemDefinition;
class UCommonTextBlock;
class UTexture2D;
class UImage;
class UCanvasPanel;

/** An authored service slot using the same item visual and tooltip as the inventory. */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDNPCServiceItemWidget : public UPDButtonBase, public IPDInventoryPresentationProvider
{
	GENERATED_BODY()
public:
	UPDNPCServiceItemWidget(const FObjectInitializer& Initializer);
	void Configure(const UPDItemDefinition& Definition, FText Count, FText Status = FText::GetEmpty(), bool bMissing = false, bool bInLocked = false);
	void SetCraftMaterialShortage(const FText& Hint);
	virtual const TSoftObjectPtr<UPDInventoryPresentation>& GetInventoryPresentationOverride() const override { return InventoryPresentation; }
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory") TSoftObjectPtr<UPDInventoryPresentation> InventoryPresentation;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory", meta = (ClampMin = "64")) float ItemSize = 112.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory") bool bShowItemTooltip = true;
protected:
	virtual void NativePreConstruct() override;
	virtual void NativeOnCurrentTextStyleChanged() override;
	virtual void NativeOnSelected(bool bBroadcast) override;
	virtual void NativeOnDeselected(bool bBroadcast) override;
	virtual void NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& Event) override;
	virtual void NativeOnAddedToFocusPath(const FFocusEvent& Event) override;
	virtual void NativeOnRemovedFromFocusPath(const FFocusEvent& Event) override;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPDInventoryItemWidget> ItemVisual;
	/** Crafting can author a compact card independently of square inventory cells. */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> RecipeIcon;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> RecipeCategoryIcon;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> RecipeCount;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> ItemName;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> ItemStatus;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCommonTextBlock> ItemShortage;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> ServiceLock;
private:
	void RefreshItem();
	UPROPERTY(Transient) FGameplayTag ItemId;
	UPROPERTY(Transient) FText DisplayName;
	UPROPERTY(Transient) FText DisplayCount;
	UPROPERTY(Transient) FText StatusText;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> Icon;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> CraftMaterialShortageBadge;
	bool bShortage = false;
	bool bServiceLocked = false;
};
