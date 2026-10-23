#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PDAnimationAuthoringLibrary.generated.h"

class USkeleton;

/** Editor scripting bridge for skeleton blend masks, whose creation and per-bone weights are C++-only engine APIs. */
UCLASS()
class TPSPORTEDITOR_API UPDAnimationAuthoringLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/**
	 * Create a skeleton blend mask, or replace every weight of an existing one. Each entry gives its bone and all
	 * descendants that weight; deeper entries override their ancestors. Refuses a same-named profile that is not a mask.
	 * Does not save.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static bool SetBlendMask(USkeleton* Skeleton, FName MaskName, const TMap<FName, float>& SubtreeWeights, FString& OutError);

	/** Stored per-bone weights of a blend profile; empty when the profile does not exist. */
	UFUNCTION(BlueprintPure, Category = "PD|Animation|Authoring")
	static TMap<FName, float> GetBlendProfileWeights(USkeleton* Skeleton, FName ProfileName);
};
