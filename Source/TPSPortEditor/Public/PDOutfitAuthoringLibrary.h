#pragma once
#include "CoreMinimal.h"
#include "ChaosOutfitAsset/SizedOutfitSource.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PDOutfitAuthoringLibrary.generated.h"

class UChaosClothAssetBase;
class UDataflow;
class UMetaHumanCharacter;
class USkeletalMesh;
class USkeleton;

USTRUCT(BlueprintType)
struct FPDDataflowObjectArray
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Outfit|Authoring")
	TArray<TObjectPtr<UObject>> Objects;
};

/**
 * Editor scripting bridge for building resizable MetaHuman Outfits from equipment meshes.
 *
 * Dataflow evaluation, Outfit baking and the merged MetaHuman head+body mesh are
 * C++-only engine APIs; this exposes the steps the MetaHuman outfit pipeline runs.
 */
UCLASS()
class TPSPORTEDITOR_API UPDOutfitAuthoringLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** One "Name|ValueType|Container|TypeObject" line per variable of the Dataflow graph. */
	UFUNCTION(BlueprintCallable, Category = "PD|Outfit|Authoring")
	static FString DescribeDataflowVariables(UDataflow* Dataflow);

	/** One "Type|Name" line per node of the Dataflow graph. */
	UFUNCTION(BlueprintCallable, Category = "PD|Outfit|Authoring")
	static FString DescribeDataflowNodes(UDataflow* Dataflow);

	/**
	 * Set a property on every node of the given type from export text (an asset path, "True", "0").
	 * Templates such as DF_SkeletalMeshClothTemplate take their inputs as node properties, not variables.
	 * Returns the number of nodes changed.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Outfit|Authoring")
	static int32 SetDataflowNodeProperty(UDataflow* Dataflow, FName NodeType, FName PropertyName, const FString& ValueText);

	/** A new empty Chaos Cloth Asset, or an Outfit Asset when bOutfit, at a long package path. */
	UFUNCTION(BlueprintCallable, Category = "PD|Outfit|Authoring")
	static UChaosClothAssetBase* CreateClothOrOutfitAsset(const FString& AssetPath, bool bOutfit);

	/** Point the asset at a Dataflow graph, override its variables and regenerate the asset from it. */
	UFUNCTION(BlueprintCallable, Category = "PD|Outfit|Authoring")
	static bool RegenerateFromDataflow(UChaosClothAssetBase* Asset, UDataflow* Dataflow, FName Terminal,
		const TMap<FName, UObject*>& ObjectVariables, const TMap<FName, bool>& BoolVariables,
		const TMap<FName, FPDDataflowObjectArray>& ObjectArrayVariables,
		FName SizedSourcesVariable, const TArray<FChaosSizedOutfitSource>& SizedSources, FString& OutError);

	/** Bake a cloth or outfit asset into a new SkeletalMesh asset on the given skeleton, as Production MetaHuman builds do. */
	UFUNCTION(BlueprintCallable, Category = "PD|Outfit|Authoring")
	static USkeletalMesh* ExportToSkeletalMeshAsset(UChaosClothAssetBase* Asset, const FString& AssetPath, USkeleton* Skeleton);

	/** The merged MetaHuman head+body mesh that Outfit sizing and resizing take as the body. */
	UFUNCTION(BlueprintCallable, Category = "PD|Outfit|Authoring")
	static USkeletalMesh* CreateCombinedFaceAndBodyMesh(UMetaHumanCharacter* Character, const FString& AssetPath);
};
