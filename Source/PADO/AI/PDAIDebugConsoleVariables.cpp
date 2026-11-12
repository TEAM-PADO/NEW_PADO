#include "HAL/IConsoleManager.h"

namespace
{
	// The imported locomotion/Foley graphs read these sample controls each update.
	// Zero preserves their existing fallback behavior while making the controls valid.
	TAutoConsoleVariable<int32> MMDatabaseLOD(TEXT("DDCvar.MMDatabaseLOD"), 0, TEXT("Motion matching database LOD override."));
	TAutoConsoleVariable<float> TranslationRadius(TEXT("DDCvar.OffsetRootBone.TranslationRadius"), 0.0f, TEXT("Offset root bone translation radius override."));
	TAutoConsoleVariable<int32> ThreadSafeUpdate(TEXT("DDCVar.ThreadSafeAnimationUpdate.Enable"), 0, TEXT("Enable the imported animation graph's thread-safe update path."));
	TAutoConsoleVariable<int32> DrawCharacterShapes(TEXT("DDCvar.DrawCharacterDebugShapes"), 0, TEXT("Draw imported character debug shapes."));
	TAutoConsoleVariable<int32> LocomotionSetup(TEXT("DDCVar.LocomotionSetupCMC"), 0, TEXT("Imported CMC locomotion setup selector."));
	TAutoConsoleVariable<int32> DrawFoleyShapes(TEXT("DDCvar.DrawVisLogShapesForFoleySounds"), 0, TEXT("Draw imported Foley sound debug shapes."));
}
