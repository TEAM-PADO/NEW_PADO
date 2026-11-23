// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDUserWidget.h"
#include "Styling/SlateBrush.h"
#include "UI/Common/PDUIAccentMotion.h"
#include "PDSettingRowFrameWidget.generated.h"

class UCommonTextBlock;

/**
 * 옵션 줄의 공통 틀이다. 줄 높이·배경·여백·항목 이름 글꼴을 이 WBP 한 곳에서 정한다.
 * 종류별 줄 WBP는 이 틀을 Frame_Row로 하나 놓고, 틀의 Named Slot(Slot_Value)에 조작 위젯을 넣는다.
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDSettingRowFrameWidget : public UPDUserWidget
{
	GENERATED_BODY()

public:
	void SetLabel(const FText& InLabel);
	void SetHighlighted(bool bHighlighted, bool bShowOutline = true);
	virtual void NativePreConstruct() override;
	virtual void NativeDestruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

protected:
	/** Hover/focus appearance belongs to the frame WBP, alongside Border_Row's resting brush. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Appearance")
	FSlateBrush HighlightedBrush;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	EPDUIChromeColor HighlightedFillRole = EPDUIChromeColor::None;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	EPDUIChromeColor HighlightedOutlineRole = EPDUIChromeColor::None;

private:
	TOptional<FSlateBrush> RestingBrush;
	FPDUIAccentMotion AccentMotion;
	bool bWasHighlighted = false;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> Text_Label;
};
