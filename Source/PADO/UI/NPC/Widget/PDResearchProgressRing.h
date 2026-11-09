#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "PDResearchProgressRing.generated.h"

/** Authored research progress: confirmed levels fill clockwise, independent of selection. */
UCLASS()
class PADO_API UPDResearchProgressRing : public UWidget
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Research|Appearance") float Diameter = 96.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Research|Appearance") float Thickness = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Research|Appearance") float SegmentGapDegrees = 7.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Research|Appearance") FLinearColor EmptyColor = FLinearColor(.08f, .15f, .20f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Research|Appearance") FLinearColor ProgressColor = FLinearColor(.16f, .56f, .70f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Research|Appearance") FLinearColor FocusColor = FLinearColor(.58f, .83f, .88f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Research|Preview", meta = (ClampMin = "0")) int32 CompletedLevels = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Research|Preview", meta = (ClampMin = "1")) int32 MaximumLevels = 5;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Research|Preview") bool bFocused = false;
	void SetProgress(int32 Completed, int32 Maximum);
	void SetFocused(bool bValue);
	virtual void SynchronizeProperties() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
private:
	TSharedPtr<class SResearchProgressRing> Ring;
};
