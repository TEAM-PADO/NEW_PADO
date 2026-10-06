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
};
