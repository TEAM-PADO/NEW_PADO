#pragma once

#include "CoreMinimal.h"

class UUserWidget;
class FActiveTimerHandle;
class UImage;
struct FSlateBrush;
struct FGeometry;
class FSlateWindowElementList;
class FWidgetStyle;

/** Short, event-driven accents. Settled inventory tiles do not register a timer. */
struct FPDUIAccentMotion
{
	FName ImageName=TEXT("FX_Interaction");
	float Level = 0.f;
	float Target = 0.f;
	float Elapsed = MAX_flt;
	float Duration = 0.f;
	float FocusSpeed = 0.f;
	TWeakPtr<FActiveTimerHandle> Timer;

	void SetTarget(UUserWidget& Owner, bool bFocused, bool bPulse);
	/** Item selection stays warm; hover/focus adds a separate travelling highlight. */
	void SetItemState(UUserWidget& Owner, bool bSelected, bool bAttention, bool bPulse);
	void Advance(UUserWidget& Owner, float DeltaSeconds);
	void Reset(UUserWidget& Owner);
};

namespace PDUIAccent
{
	/** The authored image/material owns geometry, tint and maximum strength. */
	void Paint(UUserWidget& Owner, FName ImageName, float Focus, float Pulse, float Phase);
	void Paint(UImage* Image, float Focus, float Pulse, float Phase);
	/** Keep the authored image as state/material storage; paint its contour on the real control surface. */
	void UseSurfaceGeometry(UUserWidget& Owner, FName ImageName);
	int32 PaintSurface(const UUserWidget& Owner, FName ImageName, const FGeometry& Root,
		const FGeometry& Surface, const FSlateBrush& SurfaceBrush, FSlateWindowElementList& Elements,
		int32 Layer, const FWidgetStyle& Style, bool bEnabled, float FallbackCornerRatio = 0.f);
}
