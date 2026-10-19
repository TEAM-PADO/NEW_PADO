// Copyright PADO. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "InputCoreTypes.h"
#include "PDInputKeyWidget.generated.h"

namespace PDInputKey
{
 PADO_API FVector2D Measure(const FText& Label, float Height);
 PADO_API FVector2D Measure(const FKey& Key, float Height);
 PADO_API void Draw(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, FVector2D Position, const FText& Label, float Height, float Scale = 1.f, FKey Key = FKey());
}

/** Display-only white keycap; reads the caller's current mapped key. */
UCLASS()
class PADO_API UPDInputKeyWidget : public UWidget
{
 GENERATED_BODY()
public:
 void SetKey(FKey InKey);
 UPROPERTY(EditAnywhere, Category="Input") FKey Key = EKeys::E;
 UPROPERTY(EditAnywhere, Category="Input", meta=(ClampMin="16")) float IconHeight = 26.f;
 virtual void SynchronizeProperties() override;
 virtual void ReleaseSlateResources(bool bReleaseChildren) override;
protected:
 virtual TSharedRef<SWidget> RebuildWidget() override;
private:
 TSharedPtr<class SPDInputKey> KeyWidget;
};
