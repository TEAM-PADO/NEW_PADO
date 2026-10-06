#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "TPSAnimationTypes.h"
#include "Animation/AnimNodeReference.h"
#include "Animation/TrajectoryTypes.h"
#include "AnimationWarpingTypes.h"
#include "BoneControllers/AnimNode_FootPlacement.h"
#include "BoneControllers/AnimNode_OrientationWarping.h"
#include "PoseSearch/PoseSearchLibrary.h"
#include "PoseSearch/PoseSearchTrajectoryLibrary.h"
#include "TPSAnimInstance.generated.h"

class UPoseSearchDatabase;
class UAnimSequenceBase;
class ACharacter;
class UTPSAnimationProfile;

/** Game animation instance: input snapshot, locomotion calculations and weapon presentation. */
UCLASS(Blueprintable, BlueprintType, Transient)
class PADO_API UTPSAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
    UPROPERTY(BlueprintReadOnly, Category="TPS|Animation")
    bool bTPSCharacterOwner = false;
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	/** This copy contains no actors, components, or other UObject references. */
	UFUNCTION(BlueprintPure, Category = "TPS|Animation", meta = (BlueprintThreadSafe))
	FTPSAnimationState GetTPSAnimationState() const { return TPSState; }

	/** Read the profile on the game thread; worker graphs use cached values/asset inputs. */
	UFUNCTION(BlueprintPure, Category = "TPS|Animation")
	UTPSAnimationProfile* GetTPSAnimationProfile() const { return TPSAnimationProfile; }

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	FTPSAnimationState TPSState;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	TObjectPtr<UTPSAnimationProfile> TPSAnimationProfile = nullptr;

	/** Cached profile weight, enabled while aiming and suppressed during full-body actions. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	float TPSAimWeight = 0.0f;

	/** Cached profile weight; the graph additionally applies its reload/hand-release curves. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	float TPSLeftHandIKWeight = 0.0f;

    // Names and types intentionally match the sample's serialized property bindings.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FTransform CharacterTransform;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FTransform CharacterTransform_LastFrame;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FTransform RootTransform;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") bool HasAcceleration = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FVector Acceleration = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FVector Acceleration_LastFrame = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") double AccelerationAmount = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") bool HasVelocity = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FVector Velocity = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FVector Velocity_LastFrame = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FVector RelativeAcceleration = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FVector VelocityAcceleration = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FVector LastNonZeroVelocity = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") double Speed2D = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Trajectory") FPoseSearchTrajectoryData TrajectoryGenerationData_Idle;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Trajectory") FPoseSearchTrajectoryData TrajectoryGenerationData_Moving;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Trajectory") FTransformTrajectory Trajectory;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Trajectory") FPoseSearchTrajectory_WorldCollisionResults TrajectoryCollision;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Trajectory") float PreviousDesiredControllerYaw = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Trajectory") FVector Trj_PastVelocity = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Trajectory") FVector Trj_CurrentVelocity = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Trajectory") FVector Trj_FutureVelocity = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Motion Matching") int32 MMDatabaseLOD = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Motion Matching") TObjectPtr<UObject> CurrentSelectedAnim;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Motion Matching") TObjectPtr<UPoseSearchDatabase> CurrentSelectedDatabase;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Motion Matching") TArray<TObjectPtr<UPoseSearchDatabase>> ValidDatabases;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Motion Matching") TArray<FName> CurrentDatabaseTags;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") double HeavyLandSpeedThreshold = 700.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FTransform InteractionTransform;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") bool OffsetRootBoneEnabled = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") bool UseExperimentalStateMachine = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") bool DebugExperimentalStateMachine = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") bool NoValidAnim = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") bool HasOwningActor = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") bool UseThreadSafeUpdateAnimation = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FRotator TargetRotation;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") FRotator TargetRotationOnTransitionStart;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") double TargetRotationDelta = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") double OffsetRootTranslationRadius = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Foot Placement") FFootPlacementPlantSettings PlantSettings_Default;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Foot Placement") FFootPlacementPlantSettings PlantSettings_Stops;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Foot Placement") FFootPlacementInterpolationSettings InterpolationSettings_Default;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Foot Placement") FFootPlacementInterpolationSettings InterpolationSettings_Stops;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") int32 LocomotionSetup = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Foot Placement") int32 FootPlacementMode = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TPS|Locomotion") TArray<TObjectPtr<UAnimationAsset>> ValidAnims;
    /** Dummy animation containing the sample's thread-safe StrafeOffset curves. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TPS|Locomotion") TObjectPtr<UAnimSequenceBase> StrafeOffsetAnimation;

    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSUpdateTrajectory();
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSUpdateEssentialValues(const FAnimNodeReference& OffsetRoot);
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSUpdateStates();
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSUpdateMovementDirection();
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSUpdateTargetRotation();
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSUpdateTransitionTargetRotation();
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSUpdateMotionMatchingPostSelection(const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|GASP") void TPSUpdateCVarDrivenVariables();

    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSIsMoving() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSIsStarting() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSIsPivoting() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) FVector TPSCalculateRelativeAccelerationAmount() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSShouldTurnInPlace() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSShouldSpinTransition() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSJustTraversed() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSJustLandedLight() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSJustLandedHeavy() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSEnableAO() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) FVector2D TPSGetAOValue() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) double TPSGetAOYaw() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) FVector2D TPSGetLeanAmount() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) double TPSGetTrajectoryTurnAngle() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) double TPSGetLandVelocity() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) FQuat TPSGetDesiredFacing() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) double TPSGetStrafeYawRotationOffset() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) double TPSGetMMBlendTime() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) EPoseSearchInterruptMode TPSGetMMInterruptMode() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) EOffsetRootBoneMode TPSGetOffsetRootRotationMode() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) EOffsetRootBoneMode TPSGetOffsetRootTranslationMode() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) double TPSGetOffsetRootTranslationHalfLife() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) double TPSGetOffsetRootTranslationRadius() const { return OffsetRootTranslationRadius; }
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) EOrientationWarpingSpace TPSGetOrientationWarpingSpace() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) double TPSGetMMNotifyRecencyTimeOut() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSAllowFootPinning() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSEnableSteering(const FAnimNodeReference& Node) const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSIsAnimationAlmostComplete(const FAnimNodeReference& BlendStack) const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) double TPSGetDynamicPlayRate(const FAnimNodeReference& BlendStackInput) const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) FFootPlacementPlantSettings TPSGetFootPlacementPlantSettings() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) FFootPlacementInterpolationSettings TPSGetFootPlacementInterpolationSettings() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSGetMovementDirectionThresholds(double& FL, double& FR, double& BL, double& BR) const;

private:
    // Only the sample's asset enum/UDS schema is reflected. All arithmetic above is native.
    // Bindings are rebuilt on initialization/reinstancing; workers only access this instance's values.
    struct FEnumBinding
    {
        FByteProperty* Property = nullptr;
        TMap<FName, uint8> Entries;
    };
    TMap<FName, FEnumBinding> EnumBindings;
    FStructProperty* CharacterPropertiesProperty = nullptr;
    TMap<FName, FProperty*> CharacterFields;
    FStructProperty* InputStateProperty = nullptr;
    FBoolProperty* WantsToAimProperty = nullptr;
    FStructProperty* BlendStackInputsProperty = nullptr;
    FBoolProperty* BlendStackLoopProperty = nullptr;
    FArrayProperty* BlendStackTagsProperty = nullptr;
    FStructProperty* MovementThresholdsProperty = nullptr;
    TArray<FProperty*> MovementThresholdFields;
    void CacheSampleBindings();
    bool EnumIs(FName Variable, FName Label) const;
    void SetEnum(FName Variable, FName Label);
    void CopyEnum(FName Source, FName Target);
    void CopyCharacterEnum(FName Field, FName Target);
    FName CharacterEnumLabel(FName Field) const;
    const void* CharacterPropertiesAddress() const;
    FVector CharacterVector(FName Field, const FVector& Fallback) const;
    FRotator CharacterRotation(FName Field, const FRotator& Fallback) const;
    double CharacterNumber(FName Field, double Fallback) const;
    bool CharacterBool(FName Field, bool Fallback) const;
    bool WantsToAim() const;
    bool IsBlendStackLoop() const;
    bool HasStopTag() const;

    void InitializeLocomotion();
	TWeakObjectPtr<ACharacter> PreviousCharacter;
	bool bHasPreviousState = false;
};
