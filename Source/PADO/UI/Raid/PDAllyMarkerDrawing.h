#pragma once

#include "CoreMinimal.h"
#include "Character/Enum/PDLifeState.h"

struct FGeometry;
class FSlateWindowElementList;

namespace PDAllyMarkerDrawing
{
	inline constexpr float MedicalMarkerSize = 24.f;
	inline const FLinearColor MedicalMarkerColor(.64f, .96f, .9f);

	void Paint(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer,
		const FVector2D& Center, EPDLifeState LifeState, const FLinearColor& Tint, float Scale, bool bShowMedicalCross);
}
