#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TPSPortAnimationLibrary.generated.h"
class UAnimBlueprint;
class UAnimInstance;
class UPoseSearchDatabase;
class UChooserTable;
class UAnimSequence;
class UAnimationAsset;

/** Editor setup operations invoked through Narsha. Never linked into a game build. */
UCLASS()
class TPSPORTEDITOR_API UTPSPortAnimationLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    /** Drive both Hold layers by TPSHoldArmsWeight, so clips whose database already holds the weapon keep their own arms.
     * Removes any weapon-specific Hold branch. Keeps Enum pose selection and ADS graphs; never compiles or saves. */
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static bool ConfigureWeaponBodyHold(UAnimBlueprint* Blueprint, TArray<FString>& OutChanges);

    /** Restore engine node initialization and clear property bindings shadowing wired inputs.
     * Preserves node identities, graph wiring and unconnected property bindings. Never compiles or saves. */
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static int32 RepairAnimationNodeBindings(UAnimBlueprint* Blueprint, TArray<FString>& OutChanges);

    /** Observe evaluated inputs by editor node identity, rather than assuming graph wires execute. */
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static FString CaptureAnimationNodeInputs(UAnimInstance* Instance, const TArray<FName>& NodeNames);

    /** Remove an explicitly reviewed set from the main AnimGraph. Never compiles or saves. */
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static bool RemoveAnimGraphNodes(UAnimBlueprint* Blueprint, const TArray<FName>& NodeNames, FString& OutError);

    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static bool BuildPresentationGraph(UAnimBlueprint* Blueprint, FName UpperBodyBone,
        FName UpperBodySlot, FName PulseSlot, FName FullBodySlot, FString& OutError);

    /** One-time setup: move gait-change clips from a loop DB into its duplicate,
     * add a gated Chooser row, and preserve shared normalization. Does not save. */
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static bool SplitGaitTransitionDatabase(UPoseSearchDatabase* Loops,
        UPoseSearchDatabase* Transitions, UChooserTable* Chooser, FString& OutReport);

    /** Restore the source loop ordering and selection rules, preserving later candidate rows. Never saves. */
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static bool RestoreGaitTransitionDatabase(UPoseSearchDatabase* Loops,
        UPoseSearchDatabase* Transitions, UChooserTable* Chooser,
        const TArray<UAnimSequence*>& OriginalOrder, bool bDryRun, FString& OutReport);

    /** Append reviewed Neutral sequences using an existing row's search settings. Never saves. */
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static FString AppendLocomotionCandidates(UPoseSearchDatabase* Database,
        const TArray<UAnimSequence*>& Sequences, int32 TemplateIndex = 0);

    /** Match reviewed source candidates/order, only removing explicitly allowed extras. Never saves. */
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static FString MatchSourceDatabaseCandidates(UPoseSearchDatabase* Database,
        const TArray<UAnimationAsset*>& SourceOrder, const TArray<UAnimSequence*>& RemovableExtras, bool bDryRun);

    /** Wait for a database's derived index and report indexed poses per animation. Read-only authored data. */
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static FString VerifyPoseSearchIndex(UPoseSearchDatabase* Database);

    /** Remove a final optional branch gated by one bool column; preserve preceding LOD rows. Does not save. */
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static bool RemoveGatedDatabaseChooserRow(UChooserTable* Parent, UChooserTable* Branch, FName Predicate);
};
