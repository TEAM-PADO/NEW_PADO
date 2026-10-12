#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PDTraversalEditorLibrary.generated.h"
class UBlueprint;
class UAnimMontage;
class ACharacter;
class UChooserTable;

UCLASS()
class TPSPORTEDITOR_API UPDTraversalEditorLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    /** Builds editor-only traversal search indexes without consuming pose selection history. */
    UFUNCTION(BlueprintCallable, Category="PD|Traversal|Editor") static int32 PrepareTraversalChooser(UChooserTable* Chooser);
    UFUNCTION(BlueprintCallable, Category="PD|Traversal|Editor") static FString DescribeEnum(UEnum* Enum);
    /** Reparents only the reviewed imported channel and removes its five/six-node query adapter. */
    UFUNCTION(BlueprintCallable, Category="PD|Traversal|Editor") static bool UseNativePoseQuery(UBlueprint* Blueprint, bool bHeading);
    UFUNCTION(BlueprintCallable, Category="PD|Traversal|Editor") static int32 UseNativeBlendOutNotify(const TArray<UAnimMontage*>& Montages, UBlueprint* LegacyNotify);
    /** PIE verification through the existing controller's actual Enhanced Input Jump binding. */
    UFUNCTION(BlueprintCallable, Category="PD|Traversal|Editor") static bool InjectJump(ACharacter* Character, bool bPressed);
    UFUNCTION(BlueprintCallable, Category="PD|Traversal|Editor") static FString CaptureTraversalState(ACharacter* Character);
    /** Selects for inspection; consumes PoseSearch reselection history, so do not call before an input test. */
    UFUNCTION(BlueprintCallable, Category="PD|Traversal|Editor") static FString DescribeTraversalCandidate(ACharacter* Character);
};
