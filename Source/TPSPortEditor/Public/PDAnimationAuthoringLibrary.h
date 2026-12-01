#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Misc/FrameRate.h"
#include "PDAnimationAuthoringLibrary.generated.h"

class USkeleton;
class USkeletalMesh;
class UBlueprint;
class UPoseSearchDatabase;
class UAnimSequence;
class UChooserTable;

/** Editor scripting bridge for skeleton blend masks, whose creation and per-bone weights are C++-only engine APIs. */
UCLASS()
class TPSPORTEDITOR_API UPDAnimationAuthoringLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Remap hard and soft references throughout one project asset's owned objects. Does not save or compile. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static int32 RemapAssetReferences(UObject* Asset, const TMap<UObject*, UObject*>& Replacements);

	/** Copy GASP virtual bones, slots and blend profiles; target-only mask bones inherit their parent's weight. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static FString ConfigureNativeSkeleton(USkeleton* Source, USkeleton* Target);

	/** UE 5.8's SkeletalMesh skeleton setter is not exported to Python. Preserves mesh/socket data. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static bool AssignNativeSkeleton(USkeletalMesh* Mesh, USkeleton* Skeleton);

	/** Preserve the animated, non-deforming GASP traversal attachment marker. Returns 1 changed, 0 unnecessary, -1 failure. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static int32 CopyTraversalAttachmentTrack(UAnimSequence* Source, UAnimSequence* Target);

	/** Copy corrected retargeted tracks from a temporary bake into the existing native asset, preserving all event/curve references. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static int32 CopyRetargetedBoneTracks(UAnimSequence* Source, UAnimSequence* Target);

	/** Rebuild only MoveData_Speed from source keys in the retargeted distance units; preserves key timing and interpolation. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static int32 RescaleNativeSpeedCurve(UAnimSequence* Source, UAnimSequence* Target, float DistanceScale);

	/** Align original authored curves/events with an imported clip's source-time origin. Never changes bone tracks. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static bool CopyRetimedAnimationMetadata(UAnimSequence* Source, UAnimSequence* Target,
		float SourceStartTime, float DistanceScale);

	/**
	 * Reinterpret the existing keys at FrameRate (30 fps or a multiple/factor of it) and scale RateScale by the
	 * length change, so every pose plays at the same moment as before. Float curve keys are retimed with the bones.
	 * Refuses notifies, sync markers, transform curves and attributes. Returns an empty string on success. Does not save.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static FString RetimeToFrameRate(UAnimSequence* Sequence, FFrameRate FrameRate);

	/** Promote the existing visible Body to ACharacter's native Mesh and reparent its children. Does not compile/save. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static FString PromoteMetaHumanBody(UBlueprint* Blueprint);

	/** Wait for the migrated Motion Matching index and return its number of searchable poses, or -1 on failure. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static int32 BuildPoseSearchIndex(UPoseSearchDatabase* Database);

	/** Authored animation rows, without evaluating a pose search or advancing runtime state. */
	UFUNCTION(BlueprintPure, Category = "PD|Animation|Authoring")
	static TArray<UObject*> GetDatabaseAnimationAssets(UPoseSearchDatabase* Database);

	/** Synchronize Branch In rows only from the supplied native rifle clips, without scanning unrelated assets. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static int32 SynchronizeRifleBranchInDatabase(UPoseSearchDatabase* Database, const TArray<UAnimSequence*>& Sequences);

	/** Build an enum router with a separate fallback. Leaves the referenced tables unchanged. */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static FString SetEnumBranchChooser(UChooserTable* Chooser, FName EnumProperty,
		const TMap<FName, UChooserTable*>& Branches, UChooserTable* Fallback);
	/**
	 * Create a skeleton blend mask, or replace every weight of an existing one. Each entry gives its bone and all
	 * descendants that weight; deeper entries override their ancestors. Refuses a same-named profile that is not a mask.
	 * Does not save.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Animation|Authoring")
	static bool SetBlendMask(USkeleton* Skeleton, FName MaskName, const TMap<FName, float>& SubtreeWeights, FString& OutError);

	/** Stored per-bone weights of a blend profile; empty when the profile does not exist. */
	UFUNCTION(BlueprintPure, Category = "PD|Animation|Authoring")
	static TMap<FName, float> GetBlendProfileWeights(USkeleton* Skeleton, FName ProfileName);
};
