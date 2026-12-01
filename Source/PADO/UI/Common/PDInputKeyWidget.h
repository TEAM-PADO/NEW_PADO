// Copyright PADO. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "InputCoreTypes.h"
#include "PDInputKeyWidget.generated.h"

class UPDUITheme;

namespace PDInputKey
{
 PADO_API FText KeyLabel(const FKey& Key);
 PADO_API FVector2D Measure(const FText& Label, float Height, const UPDUITheme* Theme = nullptr);
 PADO_API FVector2D Measure(const FKey& Key, float Height, const UPDUITheme* Theme = nullptr);
 PADO_API void Draw(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, FVector2D Position, const FText& Label, float Height, float Scale = 1.f, FKey Key = FKey(), const UPDUITheme* Theme = nullptr);
}

/** Display-only keycap. Its theme owns font/colors; the containing WBP owns size and placement. */
UCLASS()
class PADO_API UPDInputKeyWidget : public UWidget
{
 GENERATED_BODY()
public:
 void SetKey(FKey InKey);
 UPROPERTY(EditAnywhere, Category="Input") FKey Key = EKeys::E;
 UPROPERTY(EditAnywhere, Category="Input", meta=(ClampMin="16")) float IconHeight = 26.f;
 UPROPERTY(EditAnywhere, Category="Input") TSoftObjectPtr<UPDUITheme> ThemeOverride;
 virtual void SynchronizeProperties() override;
 virtual void ReleaseSlateResources(bool bReleaseChildren) override;
protected:
 virtual TSharedRef<SWidget> RebuildWidget() override;
private:
 TSharedPtr<class SPDInputKey> KeyWidget;
};
