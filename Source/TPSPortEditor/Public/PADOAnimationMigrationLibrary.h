#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PADOAnimationMigrationLibrary.generated.h"

/** Narrow editor tooling for the reviewed GASP library completion. Never linked into the game. */
UCLASS()
class TPSPORTEDITOR_API UPADOAnimationMigrationLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    /**
     * Copy only new .uasset packages using UE's asset header patcher. The complete map also
     * remaps references to assets already present in the destination. Requires the exact
     * reviewed source/target projects, unchanged asset names and destinations below GASP.
     * Preflights every path before writing anything; never overwrites or saves existing assets.
     * Returns a JSON receipt, including any partial failures and the actual files created.
     */
    UFUNCTION(BlueprintCallable, Category="PADO|Animation Migration")
    static FString CopyMissingAnimationPackages(const FString& SourceProjectDirectory,
        const TMap<FString, FString>& PackageRemapping, const TArray<FString>& SourcePackagesToWrite);

    /** Read-only reflection export for authored Chooser/DB/Schema comparisons. Empty names exports all persistent fields. */
    UFUNCTION(BlueprintCallable, Category="PADO|Animation Migration")
    static FString ExportAuthoredProperties(UObject* Object, const TArray<FName>& PropertyNames,
        bool bIncludeOwnedObjects = false);
};
