// Copyright PADO. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PDUIAuthoringLibrary.generated.h"
class UWidgetBlueprint;

/** Metadata maintenance for saved UMG refactors. Does not create layouts, compile, or save assets. */
UCLASS()
class PADOEDITOR_API UPDUIAuthoringLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Reconcile reachable source widgets AND animations, preserving existing rename identities.
	 * Repair also detaches abandoned source objects which would not survive a save/load round trip.
	 * Returns the number of missing/stale/invalid entries. Repair must be explicitly requested. */
	UFUNCTION(BlueprintCallable, Category="PADO|UI|Authoring")
	static int32 ValidateSourceGuids(UWidgetBlueprint* Blueprint, bool bRepair = false);
};
