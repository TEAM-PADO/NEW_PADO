#pragma once
#include "CoreMinimal.h"

struct FPDMapMarkerStyle;
struct FGeometry;
class FSlateWindowElementList;
class FWidgetStyle;

/** Mechanical renderer shared by the world map and the WBP designer/legend preview. */
namespace PDMapMarkerDrawing
{
	PADO_API void Paint(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer,
		const FWidgetStyle& WidgetStyle, const FPDMapMarkerStyle& Marker, const FVector2D& Center,
		const FText& Text, const FLinearColor& ParticipantColor, bool bMine, float Scale,
		float Heading = 0.f, bool bShowLabel = true);
}
