#pragma once

#include "CoreMinimal.h"

class UUserWidget;
class UUniformGridPanel;
class USizeBox;
struct FPDRaidResultItem;

namespace PDRaidResultItems
{
	inline int32 FitColumns(float Width, float CellPitch, int32 MaxColumns)
	{
		return FMath::Clamp(FMath::FloorToInt(Width / FMath::Max(1.f, CellPitch)), 1, FMath::Max(1, MaxColumns));
	}

	void Populate(UUserWidget& Owner, UUniformGridPanel& Grid, USizeBox* Prototype,
		const TArray<FPDRaidResultItem>& Items, int32 Columns);
}
