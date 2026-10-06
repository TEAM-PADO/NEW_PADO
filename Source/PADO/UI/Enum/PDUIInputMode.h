#pragma once

#include "CoreMinimal.h"
#include "PDUIInputMode.generated.h"

/** Input a screen wants while it is the active screen. */
UENUM(BlueprintType)
enum class EPDUIInputMode : uint8
{
	/** Game input only; the screen takes no UI input. */
	Game,
	/** Game and UI input together, e.g. a list that still allows movement. */
	GameAndMenu,
	/** UI input only; game input is blocked and held keys are released. */
	Menu
};
