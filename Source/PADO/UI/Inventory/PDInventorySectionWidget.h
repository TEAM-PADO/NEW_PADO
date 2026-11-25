// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Inventory/PDInventoryLayout.h"
#include "UI/Inventory/PDInventoryPartWidget.h"
#include "PDInventorySectionWidget.generated.h"

class UBorder;
class UPanelWidget;
class UTextBlock;

/**
 * 제목이 달린 칸 묶음 하나다. 개인 인벤토리의 가방과 외부 컬럼의 상자·시체가 같이 쓴다.
 *
 *   Text_SectionName (TextBlock)   : 제목과 칸·무게. C++가 채운다
 *   Panel_Content    (PanelWidget) : 격자가 들어갈 자리. 디자이너가 미리보기로 둔 자식은 C++가 지운다
 *   Border_Label     (Border, 선택) : 제목 배경
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDInventorySectionWidget : public UPDInventoryPartWidget
{
	GENERATED_BODY()

public:
	void SetSectionTitle(const FText& InTitle);
	void SetContent(UWidget* InContent, bool bFillAvailableHeight = false);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance")
	FPDInventoryFrameAppearance AssembledFrame;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_SectionName;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPanelWidget> Panel_Content;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> Border_Label;
};
