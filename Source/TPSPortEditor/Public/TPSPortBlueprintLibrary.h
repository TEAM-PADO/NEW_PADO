#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TPSPortBlueprintLibrary.generated.h"

class UBlueprint;

/** Editor-only adapter authoring. The runtime module never loads sample struct assets. */
UCLASS()
class TPSPORTEDITOR_API UTPSPortBlueprintLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    /**
     * Implements the sample animation-state interface on a native TPS character Blueprint.
     * Compiles the result, but never saves assets. Refuses to replace hand-authored graph nodes.
     */
    UFUNCTION(BlueprintCallable, CallInEditor, Category = "TPS|Porting")
    static bool BuildCharacterAdapter(UBlueprint* CharacterBlueprint, UBlueprint* InterfaceBlueprint, FString& OutError);
};
