#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "PDNPCItemDisplay.generated.h"

class APDServiceNPC;
class UPDItemDefinition;
class UStaticMeshComponent;
class USkeletalMeshComponent;

/** Local, non-interactive presentation of a selected recipe. Appearance belongs to its Blueprint. */
UCLASS(Blueprintable)
class PADO_API APDNPCItemDisplay : public AActor
{
	GENERATED_BODY()
public:
	APDNPCItemDisplay();
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Craft Display") TObjectPtr<APDServiceNPC> ServiceNPC;
	/** Position and rotation of the display in the room are authored on this component. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Craft Display") TObjectPtr<USceneComponent> ItemAnchor;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Craft Display") TObjectPtr<USceneComponent> MeshPivot;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Craft Display") TObjectPtr<UStaticMeshComponent> StaticPreview;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Craft Display") TObjectPtr<USkeletalMeshComponent> SkeletalPreview;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Craft Display", meta = (ClampMin = "1", Units = "cm")) float DisplayDiameter = 54.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Craft Display") FRotator DefaultItemRotation = FRotator::ZeroRotator;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Craft Display") TMap<FGameplayTag, FRotator> ItemRotations;
	UFUNCTION(BlueprintCallable, Category = "Craft Display") bool ShowItem(const UPDItemDefinition* Definition);
	UFUNCTION(BlueprintCallable, Category = "Craft Display") void ClearItem();
	UFUNCTION(BlueprintPure, Category = "Craft Display") const UPDItemDefinition* GetDisplayedItem() const { return DisplayedItem; }
#if WITH_EDITORONLY_DATA
	/** Designer preview only; never becomes inventory or a pickup. */
	UPROPERTY(EditAnywhere, Category = "Craft Display|Designer Preview") TObjectPtr<UPDItemDefinition> EditorPreviewItem;
#endif
	virtual void OnConstruction(const FTransform& Transform) override;
protected:
	virtual void BeginPlay() override;
private:
	UPROPERTY(Transient) TObjectPtr<const UPDItemDefinition> DisplayedItem;
};
