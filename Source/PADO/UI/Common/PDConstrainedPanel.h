// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Components/ContentWidget.h"
#include "PDConstrainedPanel.generated.h"

/** A window's available-space constraint. Values are authored in WBP, in DPI-scaled local units.
 * Does not scale, restyle, or change input coordinates. Place under the screen's root Canvas. */
UCLASS(meta = (DisplayName = "PADO Constrained Panel"))
class PADO_API UPDConstrainedPanel : public UContentWidget
{
	GENERATED_BODY()
public:
	/** Maximum content size. Zero on an axis uses all available space. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Layout")
	FVector2D MaximumSize = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Layout")
	FMargin Padding;
	/** Position within the available space: 0=start, 0.5=center, 1=end. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Layout", meta = (ClampMin = "0", ClampMax = "1"))
	FVector2D ContentAlignment = FVector2D(.5, .5);

	static FVector2D ConstrainSize(FVector2D Available, FVector2D Maximum, const FMargin& Margin);
	virtual void SynchronizeProperties() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void OnSlotAdded(UPanelSlot* InSlot) override;
	virtual void OnSlotRemoved(UPanelSlot* InSlot) override;
private:
	TSharedPtr<class SPDConstrainedPanel> Panel;
};
