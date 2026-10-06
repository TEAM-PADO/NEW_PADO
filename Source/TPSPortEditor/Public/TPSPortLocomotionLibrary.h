#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TPSPortLocomotionLibrary.generated.h"

class UAnimBlueprint;
class UBlueprint;

/** Explicit, repeatable GASP migration. Callers back up packages and save after validation. */
UCLASS()
class TPSPORTEDITOR_API UTPSPortLocomotionLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static bool MigrateGASPLocomotion(UAnimBlueprint* Blueprint, const TArray<UBlueprint*>& DependentBlueprints, FString& OutReport);

    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static bool BuildNativeCharacterAdapter(UBlueprint* Blueprint, FString& OutError);

    /** Flatten an adapter child into a standalone BP, preserving its effective defaults.
     * Rejects child-authored logic, components and asset overrides. Does not save/delete assets. */
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static bool FlattenBlueprintParent(UBlueprint* Blueprint, FString& OutReport);

    /** Promote the existing full AnimBP; copy effective defaults from its adapter child. */
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static bool MergeAnimationAdapterDefaults(UAnimBlueprint* Child, FString& OutReport);

    /** Initialize cached reflection bindings on the CDO without changing authored defaults. */
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static bool PrepareAnimationMathVerification(UAnimBlueprint* Blueprint);

};
