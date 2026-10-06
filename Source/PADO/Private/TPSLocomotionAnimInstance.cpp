#include "TPSLocomotionAnimInstance.h"

#include "Animation/AnimSequence.h"
#include "AnimationWarpingLibrary.h"
#include "BlendStack/BlendStackAnimNodeLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "KismetAnimationLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "PoseSearch/MotionMatchingAnimNodeLibrary.h"
#include "PoseSearch/PoseSearchResult.h"
#include "UObject/UnrealType.h"
#include "UObject/StructOnScope.h"

namespace
{
FName EnumLabel(FString Label)
{
    Label.ReplaceInline(TEXT(" "), TEXT(""));
    Label.ReplaceInline(TEXT("_"), TEXT(""));
    return FName(*Label);
}

FProperty* SampleField(UStruct* Struct, FName Name)
{
    if (!Struct) return nullptr;
    FProperty* Found = nullptr;
    const FString Prefix = Name.ToString() + TEXT("_");
    for (TFieldIterator<FProperty> It(Struct); It; ++It)
    {
        if (It->GetFName() == Name || It->GetName().StartsWith(Prefix))
        {
            if (Found) return nullptr;
            Found = *It;
        }
    }
    return Found;
}

template<class T>
T ReadStruct(FProperty* Property, const void* Container, const T& Fallback)
{
    const auto* Struct = CastField<FStructProperty>(Property);
    return Container && Struct && Struct->Struct == TBaseStructure<T>::Get()
        ? *Struct->ContainerPtrToValuePtr<T>(Container) : Fallback;
}

double ReadNumber(FProperty* Property, const void* Container, double Fallback)
{
    const auto* Numeric = CastField<FNumericProperty>(Property);
    return Container && Numeric && Numeric->IsFloatingPoint()
        ? Numeric->GetFloatingPointPropertyValue(Numeric->ContainerPtrToValuePtr<void>(Container)) : Fallback;
}

double MapRange(double Value, double Min, double Max, double OutMin, double OutMax)
{
    return FMath::GetMappedRangeValueClamped(FVector2D(Min, Max), FVector2D(OutMin, OutMax), Value);
}
}

void UTPSLocomotionAnimInstance::NativeInitializeAnimation()
{
    Super::NativeInitializeAnimation();
    CacheSampleBindings();
    CharacterTransform = CharacterTransform_LastFrame = RootTransform = FTransform::Identity;
    Acceleration = Acceleration_LastFrame = Velocity = Velocity_LastFrame = FVector::ZeroVector;
    RelativeAcceleration = VelocityAcceleration = LastNonZeroVelocity = FVector::ZeroVector;
    Trj_PastVelocity = Trj_CurrentVelocity = Trj_FutureVelocity = FVector::ZeroVector;
    HasAcceleration = HasVelocity = HasOwningActor = false;
    AccelerationAmount = Speed2D = TargetRotationDelta = 0.0;
    TargetRotation = TargetRotationOnTransitionStart = FRotator::ZeroRotator;
    Trajectory.Samples.Reset();
    TrajectoryCollision = FPoseSearchTrajectory_WorldCollisionResults();
    PreviousDesiredControllerYaw = 0.f;
    SetEnum(TEXT("MovementState"), TEXT("Idle"));
    SetEnum(TEXT("MovementState_LastFrame"), TEXT("Moving"));
}

void UTPSLocomotionAnimInstance::CacheSampleBindings()
{
    EnumBindings.Reset();
    const FName Variables[] = { TEXT("MovementMode"), TEXT("MovementMode_LastFrame"),
        TEXT("RotationMode"), TEXT("RotationMode_LastFrame"), TEXT("MovementState"), TEXT("MovementState_LastFrame"),
        TEXT("Gait"), TEXT("Gait_LastFrame"), TEXT("Stance"), TEXT("Stance_LastFrame"),
        TEXT("MovementDirection"), TEXT("MovementDirectionLastFrame"), TEXT("MovementDirectionBias") };
    for (FName Name : Variables)
    {
        FEnumBinding Binding;
        Binding.Property = FindFProperty<FByteProperty>(GetClass(), Name);
        if (!Binding.Property || !Binding.Property->Enum) continue;
        UEnum* Enum = Binding.Property->Enum;
        for (int32 Index = 0; Index < Enum->NumEnums(); ++Index)
        {
            if (!Enum->HasMetaData(TEXT("Hidden"), Index))
                Binding.Entries.Add(EnumLabel(Enum->GetDisplayNameTextByIndex(Index).ToString()), uint8(Enum->GetValueByIndex(Index)));
        }
        EnumBindings.Add(Name, MoveTemp(Binding));
    }
    CharacterPropertiesProperty = FindFProperty<FStructProperty>(GetClass(), TEXT("CharacterProperties"));
    CharacterFields.Reset();
    const FName Fields[] = { TEXT("ActorTransform"), TEXT("Velocity"), TEXT("InputAcceleration"),
        TEXT("CurrentMaxAcceleration"), TEXT("CurrentMaxDeceleration"), TEXT("OrientationIntent"), TEXT("AimingRotation"),
        TEXT("JustLanded"), TEXT("LandVelocity"), TEXT("MovementMode"), TEXT("RotationMode"), TEXT("Gait"), TEXT("Stance") };
    if (CharacterPropertiesProperty)
        for (FName Field : Fields) CharacterFields.Add(Field, SampleField(CharacterPropertiesProperty->Struct, Field));
    InputStateProperty = CharacterPropertiesProperty
        ? CastField<FStructProperty>(SampleField(CharacterPropertiesProperty->Struct, TEXT("InputState"))) : nullptr;
    WantsToAimProperty = InputStateProperty ? CastField<FBoolProperty>(SampleField(InputStateProperty->Struct, TEXT("WantsToAim"))) : nullptr;
    BlendStackInputsProperty = FindFProperty<FStructProperty>(GetClass(), TEXT("BlendStackInputs"));
    BlendStackLoopProperty = BlendStackInputsProperty ? CastField<FBoolProperty>(SampleField(BlendStackInputsProperty->Struct, TEXT("Loop"))) : nullptr;
    BlendStackTagsProperty = BlendStackInputsProperty ? CastField<FArrayProperty>(SampleField(BlendStackInputsProperty->Struct, TEXT("Tags"))) : nullptr;
    if (BlendStackTagsProperty && !CastField<FNameProperty>(BlendStackTagsProperty->Inner)) BlendStackTagsProperty = nullptr;
    MovementThresholdsProperty = FindFProperty<FStructProperty>(GetClass(), TEXT("MovementDirectionThresholds"));
    MovementThresholdFields.Reset();
    if (MovementThresholdsProperty)
        for (FName Field : { FName(TEXT("FL")), FName(TEXT("FR")), FName(TEXT("BL")), FName(TEXT("BR")) })
            MovementThresholdFields.Add(SampleField(MovementThresholdsProperty->Struct, Field));
}

bool UTPSLocomotionAnimInstance::EnumIs(FName Variable, FName Label) const
{
    const FEnumBinding* Binding = EnumBindings.Find(Variable);
    const uint8* Value = Binding ? Binding->Entries.Find(EnumLabel(Label.ToString())) : nullptr;
    return Value && Binding->Property->GetPropertyValue_InContainer(this) == *Value;
}

void UTPSLocomotionAnimInstance::SetEnum(FName Variable, FName Label)
{
    const FEnumBinding* Binding = EnumBindings.Find(Variable);
    const uint8* Value = Binding ? Binding->Entries.Find(EnumLabel(Label.ToString())) : nullptr;
    if (Value) Binding->Property->SetPropertyValue_InContainer(this, *Value);
}

void UTPSLocomotionAnimInstance::CopyEnum(FName Source, FName Target)
{
    const FEnumBinding* From = EnumBindings.Find(Source);
    const FEnumBinding* To = EnumBindings.Find(Target);
    if (From && To && From->Property->Enum == To->Property->Enum)
        To->Property->SetPropertyValue_InContainer(this, From->Property->GetPropertyValue_InContainer(this));
}

const void* UTPSLocomotionAnimInstance::CharacterPropertiesAddress() const
{
    return CharacterPropertiesProperty ? CharacterPropertiesProperty->ContainerPtrToValuePtr<void>(this) : nullptr;
}

FName UTPSLocomotionAnimInstance::CharacterEnumLabel(FName Field) const
{
    const auto* Byte = CastField<FByteProperty>(CharacterFields.FindRef(Field));
    if (!Byte || !Byte->Enum || !CharacterPropertiesAddress()) return NAME_None;
    const int64 Value = Byte->GetPropertyValue_InContainer(CharacterPropertiesAddress());
    return EnumLabel(Byte->Enum->GetDisplayNameTextByValue(Value).ToString());
}

void UTPSLocomotionAnimInstance::CopyCharacterEnum(FName Field, FName Target)
{
    // Use cached destination labels. Serialized NewEnumerator suffixes are not ordinals.
    const auto* Source = CastField<FByteProperty>(CharacterFields.FindRef(Field));
    const FEnumBinding* Destination = EnumBindings.Find(Target);
    if (Source && Destination && Source->Enum == Destination->Property->Enum)
        Destination->Property->SetPropertyValue_InContainer(this, Source->GetPropertyValue_InContainer(CharacterPropertiesAddress()));
}

FVector UTPSLocomotionAnimInstance::CharacterVector(FName Field, const FVector& Fallback) const
{
    return ReadStruct(CharacterFields.FindRef(Field), CharacterPropertiesAddress(), Fallback);
}

FRotator UTPSLocomotionAnimInstance::CharacterRotation(FName Field, const FRotator& Fallback) const
{
    return ReadStruct(CharacterFields.FindRef(Field), CharacterPropertiesAddress(), Fallback);
}

double UTPSLocomotionAnimInstance::CharacterNumber(FName Field, double Fallback) const
{
    return ReadNumber(CharacterFields.FindRef(Field), CharacterPropertiesAddress(), Fallback);
}

bool UTPSLocomotionAnimInstance::CharacterBool(FName Field, bool Fallback) const
{
    const auto* Bool = CastField<FBoolProperty>(CharacterFields.FindRef(Field));
    return Bool && CharacterPropertiesAddress() ? Bool->GetPropertyValue_InContainer(CharacterPropertiesAddress()) : Fallback;
}

bool UTPSLocomotionAnimInstance::WantsToAim() const
{
    return WantsToAimProperty && InputStateProperty && CharacterPropertiesAddress()
        ? WantsToAimProperty->GetPropertyValue_InContainer(InputStateProperty->ContainerPtrToValuePtr<void>(CharacterPropertiesAddress()))
        : TPSState.bWantsToAim;
}

bool UTPSLocomotionAnimInstance::IsBlendStackLoop() const
{
    return BlendStackInputsProperty && BlendStackLoopProperty
        && BlendStackLoopProperty->GetPropertyValue_InContainer(BlendStackInputsProperty->ContainerPtrToValuePtr<void>(this));
}

bool UTPSLocomotionAnimInstance::HasStopTag() const
{
    if (!UseExperimentalStateMachine) return CurrentDatabaseTags.Contains(TEXT("Stops"));
    if (!BlendStackInputsProperty || !BlendStackTagsProperty) return false;
    const void* Struct = BlendStackInputsProperty->ContainerPtrToValuePtr<void>(this);
    FScriptArrayHelper Tags(BlendStackTagsProperty, BlendStackTagsProperty->ContainerPtrToValuePtr<void>(Struct));
    for (int32 Index = 0; Index < Tags.Num(); ++Index)
        if (*reinterpret_cast<const FName*>(Tags.GetRawPtr(Index)) == TEXT("Stop")) return true;
    return false;
}

void UTPSLocomotionAnimInstance::TPSUpdateTrajectory()
{
    FTransformTrajectory Generated;
    UPoseSearchTrajectoryLibrary::PoseSearchGenerateTransformTrajectory(this,
        Speed2D > 0.0 ? TrajectoryGenerationData_Moving : TrajectoryGenerationData_Idle,
        GetDeltaSeconds(), Trajectory, PreviousDesiredControllerYaw, Generated, -1.f, 30, 0.1f, 15);
    UPoseSearchTrajectoryLibrary::HandleTransformTrajectoryWorldCollisions(this, this, Generated, true, 0.01f,
        Trajectory, TrajectoryCollision, TraceTypeQuery1, false, {}, EDrawDebugTrace::None, true, 150.f);
    UPoseSearchTrajectoryLibrary::GetTransformTrajectoryVelocity(Trajectory, -0.3f, -0.2f, Trj_PastVelocity);
    UPoseSearchTrajectoryLibrary::GetTransformTrajectoryVelocity(Trajectory, 0.f, 0.2f, Trj_CurrentVelocity);
    UPoseSearchTrajectoryLibrary::GetTransformTrajectoryVelocity(Trajectory, 0.4f, 0.5f, Trj_FutureVelocity);
}

void UTPSLocomotionAnimInstance::TPSUpdateEssentialValues(const FAnimNodeReference& OffsetRoot)
{
    CharacterTransform_LastFrame = CharacterTransform;
    CharacterTransform = ReadStruct(CharacterFields.FindRef(TEXT("ActorTransform")), CharacterPropertiesAddress(), TPSState.ActorTransform);
    // The sample's root node is in mesh space. Its authored correction is +90 degrees yaw.
    // Preserve the active graph's unconditional OffsetRoot branch (the flag controls warping space).
    const FTransform Offset = UAnimationWarpingLibrary::GetOffsetRootTransform(OffsetRoot);
    FRotator Rotation = Offset.Rotator();
    Rotation.Yaw += 90.0;
    RootTransform = FTransform(Rotation, Offset.GetLocation(), FVector::OneVector);
    Acceleration_LastFrame = Acceleration;
    Acceleration = CharacterVector(TEXT("InputAcceleration"), TPSState.Acceleration);
    const double MaxAcceleration = CharacterNumber(TEXT("CurrentMaxAcceleration"), TPSState.MaxAcceleration);
    AccelerationAmount = MaxAcceleration != 0.0 ? Acceleration.Size() / MaxAcceleration : 0.0;
    HasAcceleration = AccelerationAmount > 0.0;
    Velocity_LastFrame = Velocity;
    Velocity = CharacterVector(TEXT("Velocity"), TPSState.Velocity);
    Speed2D = Velocity.Size2D();
    HasVelocity = Speed2D > 5.0;
    VelocityAcceleration = (Velocity - Velocity_LastFrame) / FMath::Max(double(GetDeltaSeconds()), 0.001);
    RelativeAcceleration = RootTransform.Rotator().UnrotateVector(VelocityAcceleration);
    if (HasVelocity) LastNonZeroVelocity = Velocity;
}

void UTPSLocomotionAnimInstance::TPSUpdateStates()
{
    for (FName Variable : { FName(TEXT("MovementMode")), FName(TEXT("RotationMode")), FName(TEXT("MovementState")), FName(TEXT("Gait")), FName(TEXT("Stance")) })
        CopyEnum(Variable, FName(*(Variable.ToString() + TEXT("_LastFrame"))));
    for (FName Variable : { FName(TEXT("MovementMode")), FName(TEXT("RotationMode")), FName(TEXT("Gait")), FName(TEXT("Stance")) })
        CopyCharacterEnum(Variable, Variable);
    SetEnum(TEXT("MovementState"), TPSIsMoving() ? TEXT("Moving") : TEXT("Idle"));
}

bool UTPSLocomotionAnimInstance::TPSIsMoving() const
{
    // The current project graph uses acceleration, not the disconnected future-velocity test.
    return !Velocity.Equals(FVector::ZeroVector, 0.1) && !Acceleration.Equals(FVector::ZeroVector, 0.0001);
}

bool UTPSLocomotionAnimInstance::TPSIsStarting() const
{
    return TPSIsMoving() && Trj_FutureVelocity.Size2D() >= Velocity.Size2D() + 100.0 && !CurrentDatabaseTags.Contains(TEXT("Pivots"));
}

double UTPSLocomotionAnimInstance::TPSGetTrajectoryTurnAngle() const
{
    return (Acceleration.Rotation() - Velocity.Rotation()).GetNormalized().Yaw;
}

bool UTPSLocomotionAnimInstance::TPSIsPivoting() const
{
    if (!TPSIsMoving()) return false;
    // The source pivot graphs narrow the rotator's double yaw to float before
    // comparing. Keep that rounding at exact 30/45-degree boundaries.
    const float Angle = FMath::Abs(float(TPSGetTrajectoryTurnAngle()));
    if (!UseExperimentalStateMachine)
        return Angle >= (EnumIs(TEXT("RotationMode"), TEXT("OrientToMovement")) ? 45.0
            : EnumIs(TEXT("RotationMode"), TEXT("Strafe")) ? 30.0 : 0.0);
    double Threshold = 65.0, MinSpeed = 50.0, MaxSpeed = 200.0;
    if (EnumIs(TEXT("Stance"), TEXT("Stand")))
    {
        if (EnumIs(TEXT("Gait"), TEXT("Walk"))) Threshold = MapRange(Speed2D, 150, 200, 70, 60);
        else if (EnumIs(TEXT("Gait"), TEXT("Run"))) { Threshold = MapRange(Speed2D, 300, 500, 70, 60); MinSpeed = 200; MaxSpeed = 550; }
        else { Threshold = MapRange(Speed2D, 300, 700, 60, 50); MinSpeed = 200; MaxSpeed = 700; }
    }
    return Angle >= Threshold && Speed2D >= MinSpeed && Speed2D <= MaxSpeed;
}

FVector UTPSLocomotionAnimInstance::TPSCalculateRelativeAccelerationAmount() const
{
    const double MaxAcceleration = CharacterNumber(TEXT("CurrentMaxAcceleration"), TPSState.MaxAcceleration);
    const double MaxDeceleration = CharacterNumber(TEXT("CurrentMaxDeceleration"), TPSState.MaxDeceleration);
    if (MaxAcceleration <= 0.0 || MaxDeceleration <= 0.0) return FVector::ZeroVector;
    const double Limit = FVector::DotProduct(Acceleration, Velocity) > 0.0 ? MaxAcceleration : MaxDeceleration;
    return CharacterTransform.Rotator().UnrotateVector(VelocityAcceleration.GetClampedToMaxSize(Limit) / Limit);
}

bool UTPSLocomotionAnimInstance::TPSShouldTurnInPlace() const
{
    const double Angle = (CharacterRotation(TEXT("OrientationIntent"), TPSState.OrientationIntent) - RootTransform.Rotator()).GetNormalized().Yaw;
    return FMath::Abs(Angle) >= 50.0 && (WantsToAim()
        || (EnumIs(TEXT("MovementState"), TEXT("Idle")) && EnumIs(TEXT("MovementState_LastFrame"), TEXT("Moving"))));
}

bool UTPSLocomotionAnimInstance::TPSShouldSpinTransition() const
{
    return FMath::Abs((CharacterTransform.Rotator() - RootTransform.Rotator()).GetNormalized().Yaw) >= 130.0
        && Speed2D >= 150.0 && !CurrentDatabaseTags.Contains(TEXT("Pivots"));
}

bool UTPSLocomotionAnimInstance::TPSJustTraversed() const
{
    return !IsSlotActive(TEXT("DefaultSlot")) && GetCurveValue(TEXT("MovingTraversal")) > 0.f && FMath::Abs(TPSGetTrajectoryTurnAngle()) <= 50.0;
}

bool UTPSLocomotionAnimInstance::TPSJustLandedLight() const
{
    return CharacterBool(TEXT("JustLanded"), TPSState.bJustLanded) && FMath::Abs(TPSGetLandVelocity()) < FMath::Abs(HeavyLandSpeedThreshold);
}

bool UTPSLocomotionAnimInstance::TPSJustLandedHeavy() const
{
    return CharacterBool(TEXT("JustLanded"), TPSState.bJustLanded) && FMath::Abs(TPSGetLandVelocity()) >= FMath::Abs(HeavyLandSpeedThreshold);
}

double UTPSLocomotionAnimInstance::TPSGetLandVelocity() const
{
    return CharacterVector(TEXT("LandVelocity"), TPSState.LandVelocity).Z;
}

FVector2D UTPSLocomotionAnimInstance::TPSGetAOValue() const
{
    const FRotator Aim = (CharacterRotation(TEXT("AimingRotation"), TPSState.AimRotation) - RootTransform.Rotator()).GetNormalized();
    return FVector2D(Aim.Yaw, Aim.Pitch) * (1.0 - GetCurveValue(TEXT("Disable_AO")));
}

bool UTPSLocomotionAnimInstance::TPSEnableAO() const
{
    return FMath::Abs(TPSGetAOValue().X) <= (EnumIs(TEXT("MovementState"), TEXT("Idle")) ? 115.0 : 180.0)
        && EnumIs(TEXT("RotationMode"), TEXT("Strafe")) && GetSlotMontageLocalWeight(TEXT("DefaultSlot")) < 0.5f;
}

double UTPSLocomotionAnimInstance::TPSGetAOYaw() const
{
    return EnumIs(TEXT("RotationMode"), TEXT("Strafe")) ? TPSGetAOValue().X : 0.0;
}

FVector2D UTPSLocomotionAnimInstance::TPSGetLeanAmount() const
{
    return FVector2D(TPSCalculateRelativeAccelerationAmount().Y * MapRange(Speed2D, 165, 375, 0.5, 1.0), 0.0);
}

FQuat UTPSLocomotionAnimInstance::TPSGetDesiredFacing() const
{
    return UseExperimentalStateMachine
        ? UKismetMathLibrary::ComposeRotators(TargetRotation, FRotator(0, -90, 0)).Quaternion()
        : Trajectory.GetSampleAtTime(0.5f).Facing;
}

double UTPSLocomotionAnimInstance::TPSGetStrafeYawRotationOffset() const
{
    const double Direction = UKismetAnimationLibrary::CalculateDirection(Acceleration.GetSafeNormal(),
        CharacterRotation(TEXT("OrientationIntent"), TPSState.OrientationIntent));
    const float Time = float(MapRange(Direction, -180, 180, 0, 8) / 30.0);
    FName Curve = TEXT("StrafeOffset_F");
    for (const TCHAR* Facing : { TEXT("F"), TEXT("B"), TEXT("LL"), TEXT("LR"), TEXT("RL"), TEXT("RR") })
        if (EnumIs(TEXT("MovementDirection"), Facing)) Curve = FName(*(FString(TEXT("StrafeOffset_")) + Facing));
    float Value = 0.f;
    UAnimationWarpingLibrary::GetCurveValueFromAnimation(StrafeOffsetAnimation, Curve, Time, Value);
    return Value;
}

double UTPSLocomotionAnimInstance::TPSGetMMBlendTime() const
{
    if (EnumIs(TEXT("MovementMode"), TEXT("InAir"))) return Velocity.Z > 100.0 ? 0.15 : 0.5;
    if (EnumIs(TEXT("MovementMode"), TEXT("OnGround")))
        return EnumIs(TEXT("MovementMode_LastFrame"), TEXT("OnGround")) ? 0.5
            : EnumIs(TEXT("MovementMode_LastFrame"), TEXT("InAir")) ? 0.2 : 0.0;
    return 0.0; // Unconnected enum switch outputs in the source graph.
}

EPoseSearchInterruptMode UTPSLocomotionAnimInstance::TPSGetMMInterruptMode() const
{
    const auto Changed = [this](FName Name)
    {
        const FEnumBinding* A = EnumBindings.Find(Name);
        const FEnumBinding* B = EnumBindings.Find(FName(*(Name.ToString() + TEXT("_LastFrame"))));
        return A && B && A->Property->GetPropertyValue_InContainer(this) != B->Property->GetPropertyValue_InContainer(this);
    };
    const bool Interrupt = Changed(TEXT("MovementMode"))
        || (EnumIs(TEXT("MovementMode"), TEXT("OnGround")) && (Changed(TEXT("MovementState"))
            || Changed(TEXT("Stance")) || (Changed(TEXT("Gait")) && EnumIs(TEXT("MovementState"), TEXT("Moving")))));
    return Interrupt ? EPoseSearchInterruptMode::InterruptOnDatabaseChange : EPoseSearchInterruptMode::DoNotInterrupt;
}

EOffsetRootBoneMode UTPSLocomotionAnimInstance::TPSGetOffsetRootRotationMode() const
{
    return IsSlotActive(TEXT("DefaultSlot")) ? EOffsetRootBoneMode::Release : EOffsetRootBoneMode::Accumulate;
}

EOffsetRootBoneMode UTPSLocomotionAnimInstance::TPSGetOffsetRootTranslationMode() const
{
    return !IsSlotActive(TEXT("DefaultSlot")) && EnumIs(TEXT("MovementMode"), TEXT("OnGround")) && TPSIsMoving()
        ? EOffsetRootBoneMode::Interpolate : EOffsetRootBoneMode::Release;
}

double UTPSLocomotionAnimInstance::TPSGetOffsetRootTranslationHalfLife() const
{
    return EnumIs(TEXT("MovementState"), TEXT("Moving")) ? 0.3 : 0.1;
}

EOrientationWarpingSpace UTPSLocomotionAnimInstance::TPSGetOrientationWarpingSpace() const
{
    return OffsetRootBoneEnabled ? EOrientationWarpingSpace::RootBoneTransform : EOrientationWarpingSpace::ComponentTransform;
}

double UTPSLocomotionAnimInstance::TPSGetMMNotifyRecencyTimeOut() const
{
    return EnumIs(TEXT("Gait"), TEXT("Sprint")) ? 0.16 : 0.2;
}

bool UTPSLocomotionAnimInstance::TPSAllowFootPinning() const
{
    return EnumIs(TEXT("MovementMode"), TEXT("OnGround")) && TPSIsMoving();
}

bool UTPSLocomotionAnimInstance::TPSEnableSteering(const FAnimNodeReference& Node) const
{
    return (EnumIs(TEXT("MovementState"), TEXT("Moving")) || EnumIs(TEXT("MovementMode"), TEXT("InAir")))
        && UBlendStackAnimNodeLibrary::GetCurrentBlendStackAnimIsActive(Node);
}

bool UTPSLocomotionAnimInstance::TPSIsAnimationAlmostComplete(const FAnimNodeReference& BlendStack) const
{
    EAnimNodeReferenceConversionResult Result;
    const FBlendStackAnimNodeReference Reference = UBlendStackAnimNodeLibrary::ConvertToBlendStackNode(BlendStack, Result);
    return Result == EAnimNodeReferenceConversionResult::Succeeded && !UBlendStackAnimNodeLibrary::IsCurrentAssetLooping(Reference)
        && UBlendStackAnimNodeLibrary::GetCurrentAssetTimeRemaining(Reference) <= 0.75f;
}

double UTPSLocomotionAnimInstance::TPSGetDynamicPlayRate(const FAnimNodeReference& BlendStackInput) const
{
    const UAnimSequence* Sequence = Cast<UAnimSequence>(UBlendStackAnimNodeLibrary::GetCurrentBlendStackAnimAsset(BlendStackInput));
    if (!Sequence) return 1.0;
    const float Time = UBlendStackAnimNodeLibrary::GetCurrentBlendStackAnimAssetTime(BlendStackInput);
    float Speed = 0.f, Alpha = 0.f, Min = 0.75f, Max = 1.25f;
    if (!UAnimationWarpingLibrary::GetCurveValueFromAnimation(Sequence, TEXT("Enable_Warping"), Time, Alpha)
        || !UAnimationWarpingLibrary::GetCurveValueFromAnimation(Sequence, TEXT("MoveData_Speed"), Time, Speed)) return 1.0;
    float Value;
    if (UAnimationWarpingLibrary::GetCurveValueFromAnimation(Sequence, TEXT("MinDynamicPlayRate"), Time, Value)) Min = Value;
    if (UAnimationWarpingLibrary::GetCurveValueFromAnimation(Sequence, TEXT("MaxDynamicPlayRate"), Time, Value)) Max = Value;
    return FMath::Lerp(1.0, FMath::Clamp(Speed2D / FMath::Clamp(double(Speed), 1.0, 999.0), double(Min), double(Max)), double(Alpha));
}

FFootPlacementPlantSettings UTPSLocomotionAnimInstance::TPSGetFootPlacementPlantSettings() const
{
    return HasStopTag() ? PlantSettings_Stops : PlantSettings_Default;
}

FFootPlacementInterpolationSettings UTPSLocomotionAnimInstance::TPSGetFootPlacementInterpolationSettings() const
{
    return HasStopTag() ? InterpolationSettings_Stops : InterpolationSettings_Default;
}

void UTPSLocomotionAnimInstance::TPSGetMovementDirectionThresholds(double& FL, double& FR, double& BL, double& BR) const
{
    FL = -60; FR = 60; BL = -120; BR = 120;
    if (EnumIs(TEXT("MovementDirection"), TEXT("F")) || EnumIs(TEXT("MovementDirection"), TEXT("B")) || TPSIsPivoting()) return;
    BL = -140; BR = 140;
    if (!IsBlendStackLoop() || WantsToAim()) { FL = -40; FR = 40; }
}

void UTPSLocomotionAnimInstance::TPSUpdateMovementDirection()
{
    CopyEnum(TEXT("MovementDirection"), TEXT("MovementDirectionLastFrame"));
    if (!EnumIs(TEXT("MovementState"), TEXT("Moving"))) return;
    const double Direction = UKismetAnimationLibrary::CalculateDirection(Trj_FutureVelocity.GetSafeNormal(), CharacterRotation(TEXT("OrientationIntent"), TPSState.OrientationIntent));
    double FL, FR, BL, BR;
    TPSGetMovementDirectionThresholds(FL, FR, BL, BR);
    if (MovementThresholdsProperty && MovementThresholdFields.Num() == 4)
    {
        void* Address = MovementThresholdsProperty->ContainerPtrToValuePtr<void>(this);
        const double Values[] = { FL, FR, BL, BR };
        for (int32 Index = 0; Index < 4; ++Index)
            if (auto* Property = CastField<FNumericProperty>(MovementThresholdFields[Index]))
                Property->SetFloatingPointPropertyValue(Property->ContainerPtrToValuePtr<void>(Address), Values[Index]);
    }
    FName Facing = TEXT("B");
    const bool LeftFoot = EnumIs(TEXT("MovementDirectionBias"), TEXT("LeftFootForward"));
    if (EnumIs(TEXT("RotationMode"), TEXT("OrientToMovement")) || EnumIs(TEXT("Gait"), TEXT("Sprint")) || (Direction >= FL && Direction <= FR)) Facing = TEXT("F");
    else if (Direction >= BL && Direction <= FL) Facing = LeftFoot ? TEXT("LL") : TEXT("LR");
    else if (Direction >= FR && Direction <= BR) Facing = LeftFoot ? TEXT("RL") : TEXT("RR");
    SetEnum(TEXT("MovementDirection"), Facing);
}

void UTPSLocomotionAnimInstance::TPSUpdateTargetRotation()
{
    const FRotator Intent = CharacterRotation(TEXT("OrientationIntent"), TPSState.OrientationIntent);
    if (!TPSIsMoving() || EnumIs(TEXT("RotationMode"), TEXT("OrientToMovement"))) TargetRotation = Intent;
    else if (EnumIs(TEXT("RotationMode"), TEXT("Strafe"))) { TargetRotation = Intent; TargetRotation.Yaw += TPSGetStrafeYawRotationOffset(); }
    // The Aim switch output is unconnected in the original graph: retain the previous target.
    TargetRotationDelta = (TargetRotation - RootTransform.Rotator()).GetNormalized().Yaw;
}

void UTPSLocomotionAnimInstance::TPSUpdateTransitionTargetRotation()
{
    TargetRotationOnTransitionStart = FMath::RInterpTo(TargetRotationOnTransitionStart, TargetRotation, GetDeltaSeconds(), 5.f);
}

void UTPSLocomotionAnimInstance::TPSUpdateMotionMatchingPostSelection(const FAnimNodeReference& Node)
{
    EAnimNodeReferenceConversionResult Conversion;
    const FMotionMatchingAnimNodeReference Reference = UMotionMatchingAnimNodeLibrary::ConvertToMotionMatchingNode(Node, Conversion);
    FPoseSearchBlueprintResult Result;
    bool IsValidResult = false;
    UMotionMatchingAnimNodeLibrary::GetMotionMatchingSearchResult(Reference, Result, IsValidResult);
    CurrentSelectedAnim = Result.SelectedAnim;
    CurrentSelectedDatabase = const_cast<UPoseSearchDatabase*>(Result.SelectedDatabase.Get());
    UPoseSearchLibrary::GetDatabaseTags(CurrentSelectedDatabase, CurrentDatabaseTags);
    // UE 5.8 does not export this struct's constructor across modules. Its
    // registered struct operations provide the same initialization/destruction.
    FStructOnScope BlendStorage(StaticStruct<FMotionMatchingBlueprintBlendSettings>());
    auto& Blend = *reinterpret_cast<FMotionMatchingBlueprintBlendSettings*>(BlendStorage.GetStructMemory());
    Blend.BlendTime = 0.2f;
    Blend.BlendOption = EAlphaBlendOption::HermiteCubic;
    Blend.bUseInertialBlend = false;
    UMotionMatchingAnimNodeLibrary::OverrideMotionMatchingBlendSettings(Reference, Blend);
}

void UTPSLocomotionAnimInstance::TPSUpdateCVarDrivenVariables()
{
    check(IsInGameThread());
    // The project's existing TPS branch bypasses the sample-only DDC console variables.
    if (bTPSCharacterOwner) return;
    OffsetRootBoneEnabled = UKismetSystemLibrary::GetConsoleVariableBoolValue(TEXT("a.animnode.offsetrootbone.enable"));
    MMDatabaseLOD = UKismetSystemLibrary::GetConsoleVariableIntValue(TEXT("DDCvar.MMDatabaseLOD"));
    OffsetRootTranslationRadius = UKismetSystemLibrary::GetConsoleVariableFloatValue(TEXT("DDCvar.OffsetRootBone.TranslationRadius"));
    UseThreadSafeUpdateAnimation = UKismetSystemLibrary::GetConsoleVariableBoolValue(TEXT("DDCVar.ThreadSafeAnimationUpdate.Enable"));
    DebugExperimentalStateMachine = UKismetSystemLibrary::GetConsoleVariableBoolValue(TEXT("DDCvar.DrawCharacterDebugShapes"));
    // In the active source graph LocomotionSetup overwrites the earlier tag/CVar result.
    LocomotionSetup = UKismetSystemLibrary::GetConsoleVariableIntValue(TEXT("DDCVar.LocomotionSetupCMC"));
    UseExperimentalStateMachine = LocomotionSetup != 0;
}
