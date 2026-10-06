#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TPSPortLocomotionLibrary.generated.h"

class UAnimBlueprint;
class UAnimInstance;
class UBlueprint;
class UAnimNotifyState;
class USkeletalMeshComponent;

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

    /** Replace remaining function bodies with native calls; clear BP frame scheduling. Does not save. */
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static bool MigrateRemainingGASPLocomotion(UAnimBlueprint* Blueprint, FString& OutReport);

    /** Exact graph paths and T3D, including duplicated transition names. Read-only. */
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static FString DescribeGASPGraphs(UBlueprint* Blueprint);

    /** Point calls/property paths/engine callbacks at native functions and remove ordinary adapters.
     * Interface implementation graphs are retained. Callers back up and save after verification. */
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static bool RemoveGASPFunctionAdapters(UAnimBlueprint* Blueprint, const TArray<UObject*>& DependentAssets, FString& OutReport);

    /** Authored function/interface inventory, including reflected names and binding paths. Read-only. */
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static FString DescribeGASPFunctionBindings(UAnimBlueprint* Blueprint, const TArray<UObject*>& DependentAssets);

    /** Replace the two asset interfaces and their callers with the native animation contract.
     * Rejects unexpected implementations/pin changes. Does not save or delete assets. */
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static FString MigrateGASPInterfaces(UAnimBlueprint* Blueprint, const TArray<UBlueprint*>& Callers);

    /** Verify the migrated UTPSAnimInstance through native Execute_ dispatch. */
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static FString VerifyGASPInterfaceDispatch(UAnimInstance* Instance);

    /** Editor-only fixture: set a live instance's sample Gait by the native enum label.
     * Bypasses editor editability flags for controlled Notify regression; never saves. */
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static bool SetGASPInterfaceTestGait(UAnimInstance* Instance, uint8 Gait);

    /** Tick a transient Notify with an explicit active/blending-out engine context. */
    UFUNCTION(BlueprintCallable, Category="TPS|Porting")
    static bool TickGASPInterfaceTestNotify(UAnimNotifyState* Notify, USkeletalMeshComponent* Mesh, bool Active);

};
