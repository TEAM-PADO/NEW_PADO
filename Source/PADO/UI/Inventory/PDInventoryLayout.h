#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "PDInventoryLayout.generated.h"

class UBorder;
class UTextBlock;
class UWidget;
class UWidgetTree;

/** The WBP supplies the frame used when a presentation assembles its children at runtime. */
USTRUCT()
struct FPDInventoryFrameAppearance
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FSlateBrush Brush;
	UPROPERTY(EditAnywhere) FLinearColor BrushColor = FLinearColor::White;
	UPROPERTY(EditAnywhere) FMargin Padding;

	void ApplyTo(UBorder& Frame) const;
};

namespace PDInventoryLayout
{
	UBorder* MakePanel(UWidgetTree& Tree, UTextBlock& Title, UWidget& Content, const FPDInventoryFrameAppearance& Appearance);
}
