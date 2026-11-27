#pragma once

#include "CoreMinimal.h"
#include "Character/Enum/PDLifeState.h"

struct FGeometry;
class FSlateWindowElementList;

namespace PDAllyMarkerDrawing
{
	void Paint(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer,
		const FVector2D& Center, EPDLifeState LifeState, const FLinearColor& Tint, float Scale, bool bOnMap);
}
