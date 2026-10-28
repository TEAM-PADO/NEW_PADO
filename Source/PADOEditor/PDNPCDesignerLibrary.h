#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "PDNPCDesignerLibrary.generated.h"

/** Utilities for the one-time NPC WBP migration; excluded from game builds. */
UCLASS()
class UPDNPCDesignerLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Fully load the UI package and release its file reader before replacing it. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Editor|NPC")
	static bool PrepareNPCAssetForSave(UObject* Asset);
};
