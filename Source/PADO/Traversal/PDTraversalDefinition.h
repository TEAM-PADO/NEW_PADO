#pragma once
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "PDTraversalDefinition.generated.h"
class UChooserTable;

/** Designer-owned geometry limits and the original GASP CMC animation selection contract. */
UCLASS(BlueprintType)
class PADO_API UPDTraversalDefinition : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation") TObjectPtr<UChooserTable> MontageChooser;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation") TObjectPtr<UScriptStruct> ChooserInput;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation") TObjectPtr<UScriptStruct> ChooserOutput;
    /** Baked by editor authoring; runtime never depends on UDS display-name metadata. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Animation") TMap<FName, int64> ChooserEnumValues;
    UFUNCTION(BlueprintCallable, CallInEditor, Category="Animation") bool BakeChooserContract();
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Geometry") TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Geometry", meta=(ClampMin="10", Units="cm")) float Reach = 150.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Geometry", meta=(ClampMin="1", Units="cm")) float ProbeRadius = 8.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Geometry", meta=(ClampMin="1", Units="cm")) float MinHeight = 40.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Geometry", meta=(ClampMin="1", Units="cm")) float MaxHeight = 250.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Geometry", meta=(ClampMin="1", Units="cm")) float MaxDepth = 400.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Geometry", meta=(ClampMin="1", Units="cm")) float MaxDrop = 300.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Geometry", meta=(ClampMin="0", Units="cm")) float Clearance = 2.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Network", meta=(ClampMin="0.1", Units="s")) float RequestTimeout = 2.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Network", meta=(ClampMin="1", Units="s")) float MaxDuration = 6.f;
};
