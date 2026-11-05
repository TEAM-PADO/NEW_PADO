#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PDWeaponPoseAuthoringLibrary.generated.h"

class UAnimBlueprint;
class UAimOffsetBlendSpace;
class UAnimSequence;

/** Editor-only migration of the player's authored weapon pose selection. */
UCLASS()
class TPSPORTEDITOR_API UPDWeaponPoseAuthoringLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Give existing Rifle/Shotgun/Sniper states independent enum rules, pose caches, and static aim assets. Never saves or compiles. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static bool ConfigureWeaponAimVariants(UAnimBlueprint* Blueprint,
		UAimOffsetBlendSpace* ShotgunAO, UAnimSequence* ShotgunBase,
		UAimOffsetBlendSpace* SniperAO, UAnimSequence* SniperBase, FString& OutError);
};
