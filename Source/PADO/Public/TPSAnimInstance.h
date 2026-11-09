#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "TPSAnimationTypes.h"
#include "Animation/AnimNodeReference.h"
#include "Animation/AnimExecutionContext.h"
#include "Animation/TrajectoryTypes.h"
#include "AnimationWarpingTypes.h"
#include "BoneControllers/AnimNode_FootPlacement.h"
#include "BoneControllers/AnimNode_OrientationWarping.h"
#include "PoseSearch/PoseSearchLibrary.h"
#include "PoseSearch/PoseSearchTrajectoryLibrary.h"
#include "PoseSearch/PoseSearchHistory.h"
#include "Character/Interface/PDLocomotionAnimInterface.h"
#include "Item/Struct/PDItemPresentationStruct.h"
#include "AbilitySystem/Interface/PDAimStateProvider.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "TPSAnimInstance.generated.h"

class UPoseSearchDatabase;
class UAnimSequenceBase;
class ACharacter;
class UTPSAnimationProfile;
class UChooserTable;
class APDWorldItemActor;
class USkeletalMeshComponent;
class USkeletalMesh;

/** Game animation instance: input snapshot, locomotion calculations and weapon presentation. */
UCLASS(Blueprintable, BlueprintType, Transient)
class PADO_API UTPSAnimInstance : public UAnimInstance, public IPDLocomotionAnimInterface
{
	GENERATED_BODY()

public:
    /** 게임 스레드에서 캐시한다. ABP의 병렬 상태 머신에서도 읽을 수 있다. */
    UPROPERTY(Transient, BlueprintReadOnly, Category="TPS|Health") EPDLifeState LifeState = EPDLifeState::Alive;
    UPROPERTY(Transient, BlueprintReadOnly, Category="TPS|Health") bool bReviving = false;
    UPROPERTY(Transient, BlueprintReadOnly, Category="TPS|Health") bool bBeingRevived = false;
    virtual void SetInteractionTransform_Implementation(const FTransform& Value) override;
    virtual FTransform GetInteractionTransform_Implementation() const override;
    virtual FPoseHistoryReference GetPoseHistory_Implementation() const override;
    virtual void SetNotifyTransitionReTransition_Implementation(bool Value) override;
    virtual void SetNotifyTransitionToLoop_Implementation(bool Value) override;
    virtual ETPSGait GetGait_Implementation() const override;
    virtual FTransformTrajectory GetTrajectory_Implementation() const override;

    UPROPERTY(BlueprintReadOnly, Category="TPS|Animation")
    bool bTPSCharacterOwner = false;
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
    virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

	/** This copy contains no actors, components, or other UObject references. */
	UFUNCTION(BlueprintPure, Category = "TPS|Animation", meta = (BlueprintThreadSafe))
	FTPSAnimationState GetTPSAnimationState() const { return TPSState; }

	/** Read the profile on the game thread; worker graphs use cached values/asset inputs. */
	UFUNCTION(BlueprintPure, Category = "TPS|Animation")
	UTPSAnimationProfile* GetTPSAnimationProfile() const { return TPSAnimationProfile; }

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	FTPSAnimationState TPSState;

	/** Pose of the item currently in hand, captured before the parallel AnimGraph update. Empty hands use Default. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	EPDHeldPose HeldPose = EPDHeldPose::Default;

	/** Weapon pose stage for AnimGraph transitions. Wall obstruction selects Idle without changing the character's requested aim stage. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation|Aim")
	EPDAimState AimState = EPDAimState::Idle;

	/** 총을 겨눌 공간이 벽에 막혀 기존 Idle 상체 자세를 적용하는가. 조준 입력과 이동 의도는 보존한다. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation|Aim")
	bool bWeaponObstructed = false;

	/** Movement aim intent: true for both Shouldered and Aiming. Use AimState to distinguish them. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation|Aim")
	bool bAiming = false;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation|Aim")
	bool bWantsToAim = false;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation|Aim")
	FRotator AimRotation = FRotator::ZeroRotator;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation|Aim")
	float AimYaw = 0.0f;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation|Aim")
	float AimPitch = 0.0f;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	TObjectPtr<UTPSAnimationProfile> TPSAnimationProfile = nullptr;

	/** Cached profile weight, enabled while aiming and suppressed during full-body actions. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	float TPSAimWeight = 0.0f;

	/** Weight of the Hold layers' weapon arms: 0 while the playing clip's database already holds the weapon, otherwise 1. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	float TPSHoldArmsWeight = 1.0f;

	/** Database tag declaring that its clips already hold the weapon, so the Hold layers leave their arms. */
	UFUNCTION(BlueprintPure, Category="TPS|Animation")
	static FName GetWeaponBodyDatabaseTag();

	/** Cached profile weight; the graph additionally applies its reload/hand-release curves. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	float TPSLeftHandIKWeight = 0.0f;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation|Hand IK")
	float TPSRightHandIKWeight = 0.0f;

	/** Cached in right-hand space; the rig uses the current evaluated hand_r pose. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation|Hand IK")
	FTransform TPSLeftHandTargetRelative = FTransform::Identity;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation|Hand IK")
	FTransform TPSRightHandOffset = FTransform::Identity;

	/** Socket selected by presentation logic. None releases the left hand. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation|Hand IK")
	FName ActiveLeftHandGrip = NAME_None;

	/** Override this on the source AnimBP to select other named weapon grips. Game thread only. */
	UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category = "TPS|Animation|Hand IK")
	FName SelectLeftHandGrip() const;
	virtual FName SelectLeftHandGrip_Implementation() const;

	/** Action logic may select any socket name, including None to release. Clear when the action ends/cancels. */
	UFUNCTION(BlueprintCallable, Category = "TPS|Animation|Hand IK")
	void SetLeftHandGripOverride(FName GripName);

	UFUNCTION(BlueprintCallable, Category = "TPS|Animation|Hand IK")
	void ClearLeftHandGripOverride();

	/** Duration for a grip change and for acquiring/releasing a grip. Zero switches immediately. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TPS|Animation|Hand IK", meta = (ClampMin = "0", Units = "s"))
	float LeftHandGripBlendTime = 0.15f;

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
    /** Search gait-change clips only on a moving-to-moving gait change. */
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSShouldSearchGaitTransitions() const;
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
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) double TPSGetOffsetRootRotationHalfLife() const;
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

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TPS|Selection") TObjectPtr<UChooserTable> DatabaseChooser;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="TPS|Selection") TObjectPtr<UChooserTable> StateAnimationChooser;
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSUpdateLogic();
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSUpdateMotionMatching(const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSSetBlendStackAnimFromChooser(uint8 StateMachineState, bool ForceBlend);
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSOnStateEntry(uint8 StateMachineState, bool ForceBlend, bool CaptureTargetRotation);
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSPlayLand() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSPlayMovingLand() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) FTransform TPSGetInteractionTransform() const { return InteractionTransform; }
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSSetInteractionTransform(FTransform Value);
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSSetNotifyTransitionReTransition(bool Value);
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) void TPSSetNotifyTransitionToLoop(bool Value);
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) uint8 TPSGetGait() const;
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) FTransformTrajectory TPSGetTrajectory() const { return Trajectory; }
    UFUNCTION(BlueprintCallable, Category="TPS|GASP") void TPSUpdatePropertiesFromCharacter();
    UFUNCTION(BlueprintCallable, Category="TPS|GASP", meta=(BlueprintThreadSafe)) FPoseHistoryReference TPSGetPoseHistory() const;
    /** Authored transition IDs are preserved by the one-time graph migration. */
    UFUNCTION(BlueprintPure, Category="TPS|GASP", meta=(BlueprintThreadSafe)) bool TPSEvaluateStateTransition(int32 Rule, double ElapsedTime, bool AnimationAlmostComplete) const;

    // Direct engine callbacks: the AnimBP no longer needs forwarding function graphs.
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnUpdateMotionMatching(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnMotionMatchingStateUpdated(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnUpdateTransitionToLocomotion(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnStateEntryIdleLoop(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnStateEntryTransitionToIdle(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnStateEntryLocomotionLoop(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnStateEntryTransitionToLocomotion(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnStateEntryInAirLoop(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnStateEntryTransitionToInAir(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnStateEntryIdleBreak(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnStateEntrySlideLoop(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintCallable, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) void TPSOnStateEntryTransitionToSlide(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);
    UFUNCTION(BlueprintPure, Category="TPS|AnimGraph", meta=(BlueprintThreadSafe)) bool TPSIsCurrentAnimationAlmostComplete() const;

private:
	void ResetHandGripState();
	void SynchronizeHandGripContext(const APDWorldItemActor* Item, const USkeletalMeshComponent* AttachmentMesh);
	void UpdateWeaponHandIK(float DeltaSeconds, const APDWorldItemActor* Item,
		const USkeletalMeshComponent* AttachmentMesh, bool bFullBodyAction);
	TWeakObjectPtr<const APDWorldItemActor> PreviousGripItem;
	TWeakObjectPtr<const USkeletalMeshComponent> PreviousGripBody;
	TWeakObjectPtr<USkeletalMesh> PreviousGripBodyAsset;
	FTransform LeftHandBlendStart = FTransform::Identity;
	float LeftHandBlendElapsed = 0.0f;
	bool bHasLeftHandTarget = false;
	bool bLeftHandGripOverridden = false;
	FName LeftHandGripOverride = NAME_None;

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
    void CacheSelectionBindings();
    FAnimNodeReference TaggedNode(int32 Index) const;
    int32 OffsetRootNodeIndex = INDEX_NONE;
    int32 BlendStackNodeIndex = INDEX_NONE;
    int32 PoseHistoryNodeIndex = INDEX_NONE;
    bool SampleEnumChanged(FName Current, FName Previous) const;
    bool BlendHasTag(FName Tag) const;
    void EnterNamedState(FName State, bool ForceBlend, bool CaptureTargetRotation);
    UPROPERTY(Transient) TObjectPtr<UScriptStruct> ChooserOutputSchema;
    TMap<FName, FProperty*> ChooserOutputFields;
    TMap<FName, FProperty*> BlendInputFields;
    FStructProperty* PreviousBlendInputsProperty = nullptr;
    FNumericProperty* SearchCostProperty = nullptr;
    FBoolProperty* NotifyReTransitionProperty = nullptr;
    FBoolProperty* NotifyToLoopProperty = nullptr;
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
	EPDHeldPose SearchedHeldPose = EPDHeldPose::Default;
};
