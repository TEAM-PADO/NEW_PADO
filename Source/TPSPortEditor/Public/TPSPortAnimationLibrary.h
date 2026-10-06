#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TPSPortAnimationLibrary.generated.h"
class UAnimBlueprint;

/** Editor setup operations invoked through Narsha. Never linked into a game build. */
UCLASS()
class TPSPORTEDITOR_API UTPSPortAnimationLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category="TPS Port|Editor")
    static bool BuildPresentationGraph(UAnimBlueprint* Blueprint, FName UpperBodyBone,
        FName UpperBodySlot, FName PulseSlot, FName FullBodySlot, FString& OutError);
};
