#pragma once
#include "CoreMinimal.h"
#include "PDAntiAliasingMethod.generated.h"
/** Desktop deferred renderer methods. Values match r.AntiAliasingMethod; MSAA is excluded. */
UENUM(BlueprintType)
enum class EPDAntiAliasingMethod : uint8 { None = 0, FXAA = 1, TAA = 2, TSR = 4 };
