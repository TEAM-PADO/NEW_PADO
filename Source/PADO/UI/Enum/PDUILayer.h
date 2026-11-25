#pragma once

#include "CoreMinimal.h"
#include "PDUILayer.generated.h"

/** Layers of the primary UI layout, ordered bottom to top. */
UENUM(BlueprintType)
enum class EPDUILayer : uint8
{
	/** Always-on in-game HUD. */
	HUD,
	/** Windows opened during play, e.g. inventory or ammo list. */
	GameMenu,
	/** Full menus, e.g. main menu, options, pause menu. */
	Menu,
	/** Dialogs above everything else, e.g. confirm or rejection popups. */
	Modal,
	/** Temporary screens above full menus and below confirmation dialogs. Appended to preserve serialized values. */
	Overlay
};
