#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TPSPortBlueprintLibrary.generated.h"

class UBlueprint;
class USkeletalMesh;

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

    /**
     * Adds a mesh socket, because socket and bone names are read-only to editor scripting.
     * Refuses an existing socket name or a missing bone. Marks the mesh dirty but never saves.
     */
    UFUNCTION(BlueprintCallable, CallInEditor, Category = "TPS|Porting")
    static bool AddSkeletalMeshSocket(USkeletalMesh* Mesh, FName SocketName, FName BoneName,
        FVector RelativeLocation, FRotator RelativeRotation, FString& OutError);
};
