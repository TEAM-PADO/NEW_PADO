#pragma once

#include "CoreMinimal.h"
#include "PDAICoverTypes.generated.h"

/** 수동 엄폐 지점(APDAICoverPoint)의 숨는 자세. */
UENUM(BlueprintType)
enum class EPDAICoverPosture : uint8
{
	Standing,
	Crouching
};
