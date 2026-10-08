#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TPSPortAnimationLibrary.generated.h"
class UAnimBlueprint;
class UPoseSearchDatabase;
class UChooserTable;

/** Editor setup operations invoked through Narsha. Never linked into a game build. */
UCLASS()
class TPSPORTEDITOR_API UTPSPortAnimationLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static bool BuildPresentationGraph(UAnimBlueprint* Blueprint, FName UpperBodyBone,
        FName UpperBodySlot, FName PulseSlot, FName FullBodySlot, FString& OutError);

    /** One-time setup: move gait-change clips from a loop DB into its duplicate,
     * add a gated Chooser row, and preserve shared normalization. Does not save. */
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static bool SplitGaitTransitionDatabase(UPoseSearchDatabase* Loops,
        UPoseSearchDatabase* Transitions, UChooserTable* Chooser, FString& OutReport);
};
