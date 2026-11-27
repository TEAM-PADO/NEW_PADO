// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GenericPlatform/GenericWindow.h"

namespace PDDisplayResolution
{
	struct FSelection
	{
		FIntPoint Resolution;
		TArray<FIntPoint> Options;
	};

	bool Is16By9(FIntPoint Resolution);
	FIntPoint FitViewport(FIntPoint Bounds);
	TArray<FIntPoint> GetOptions(EWindowMode::Type Mode, FIntPoint Desktop, int32 MonitorIndex = INDEX_NONE);
	FIntPoint Resolve(EWindowMode::Type Mode, FIntPoint Requested, FIntPoint Desktop, TConstArrayView<FIntPoint> Options);
	FSelection BuildSelection(EWindowMode::Type Mode, FIntPoint Requested, FIntPoint Desktop, int32 MonitorIndex);
}
