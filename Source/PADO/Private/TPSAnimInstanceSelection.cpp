#include "TPSAnimInstance.h"

#include "Animation/AnimClassInterface.h"
#include "Animation/AnimSubsystem_Tag.h"
#include "Animation/AnimationAsset.h"
#include "Animation/BlendProfile.h"
#include "BlendStack/BlendStackAnimNodeLibrary.h"
#include "Chooser.h"
#include "ChooserPropertyAccess.h"
#include "PoseSearch/MotionMatchingAnimNodeLibrary.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchResult.h"
#include "PoseSearch/PoseSearchHistoryCollectorAnimNodeLibrary.h"
#include "PoseSearch/AnimNode_PoseSearchHistoryCollector.h"
#include "TPSCharacterBase.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace
{
FProperty* Field(UStruct* Schema, FName Name)
{
    if (!Schema) return nullptr;
    const FString Prefix = Name.ToString() + TEXT("_");
    FProperty* Result = nullptr;
    for (TFieldIterator<FProperty> It(Schema); It; ++It)
        if (It->GetFName() == Name || It->GetName().StartsWith(Prefix))
        { if (Result) return nullptr; Result = *It; }
    return Result;
}

double Number(FProperty* Property, const void* Address)
{
    auto* P = CastField<FNumericProperty>(Property);
    return P && Address ? P->GetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(Address)) : 0.;
}
void SetNumber(FProperty* Property, void* Address, double Value)
{
    if (auto* P = CastField<FNumericProperty>(Property); P && Address)
        P->SetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(Address), Value);
}
void SetObject(FProperty* Property, void* Address, UObject* Value)
{
    if (auto* P = CastField<FObjectPropertyBase>(Property); P && Address)
        P->SetObjectPropertyValue_InContainer(Address, Value);
}
void SetBool(FProperty* Property, void* Address, bool Value)
{
    if (auto* P = CastField<FBoolProperty>(Property); P && Address)
        P->SetPropertyValue_InContainer(Address, Value);
}
bool IsLooping(UAnimationAsset* Asset)
{
    bool Looping = false;
    UPoseSearchLibrary::IsAnimationAssetLooping(Asset, Looping);
    return Looping;
}
}

void UTPSAnimInstance::CacheSelectionBindings()
{
    OffsetRootNodeIndex = BlendStackNodeIndex = PoseHistoryNodeIndex = INDEX_NONE;
    if (const IAnimClassInterface* Class = IAnimClassInterface::GetFromClass(GetClass()))
        if (const FAnimSubsystem_Tag* Tags = Class->FindSubsystem<FAnimSubsystem_Tag>())
        {
            OffsetRootNodeIndex = Tags->FindNodeIndexByTag(TEXT("OffsetRoot"));
            BlendStackNodeIndex = Tags->FindNodeIndexByTag(TEXT("State Machine Blend Stack"));
            PoseHistoryNodeIndex = Tags->FindNodeIndexByTag(TEXT("PoseHistory"));
        }
    ChooserOutputSchema = nullptr;
    if (StateAnimationChooser)
        for (const FInstancedStruct& Context : StateAnimationChooser->GetContextData())
            if (const auto* Struct = Context.GetPtr<FContextObjectTypeStruct>())
                ChooserOutputSchema = Struct->Struct;
    ChooserOutputFields.Reset();
    for (FName Name : {FName(TEXT("UseMM")), FName(TEXT("MMCostLimit")), FName(TEXT("StartTime")),
                      FName(TEXT("BlendTime")), FName(TEXT("BlendProfile")), FName(TEXT("Tags"))})
        ChooserOutputFields.Add(Name, Field(ChooserOutputSchema, Name));
    PreviousBlendInputsProperty = FindFProperty<FStructProperty>(GetClass(), TEXT("Previous_BlendStackInputs"));
    SearchCostProperty = FindFProperty<FNumericProperty>(GetClass(), TEXT("Search Cost"));
    NotifyReTransitionProperty = FindFProperty<FBoolProperty>(GetClass(), TEXT("NotifyTransition_Re-Transition"));
    NotifyToLoopProperty = FindFProperty<FBoolProperty>(GetClass(), TEXT("NotifyTransition_ToLoop"));
    BlendInputFields.Reset();
    for (FName Name : {FName(TEXT("Anim")), FName(TEXT("Loop")), FName(TEXT("StartTime")),
                      FName(TEXT("BlendTime")), FName(TEXT("BlendProfile")), FName(TEXT("Tags"))})
        BlendInputFields.Add(Name, BlendStackInputsProperty ? Field(BlendStackInputsProperty->Struct, Name) : nullptr);
}

FAnimNodeReference UTPSAnimInstance::TaggedNode(int32 Index) const
{
    return Index != INDEX_NONE ? FAnimNodeReference(const_cast<UTPSAnimInstance*>(this), Index) : FAnimNodeReference();
}

void UTPSAnimInstance::TPSUpdatePropertiesFromCharacter()
{
    check(IsInGameThread());
    const auto* Character = Cast<ATPSCharacterBase>(TryGetPawnOwner());
    HasOwningActor = Character != nullptr;
    if (Character && CharacterPropertiesProperty)
        Character->WriteGASPAnimationProperties(CharacterPropertiesProperty->Struct,
            CharacterPropertiesProperty->ContainerPtrToValuePtr<void>(this));
}

void UTPSAnimInstance::TPSUpdateLogic()
{
    // Match the source graph's ordering on either update thread.
    TPSUpdateTrajectory();
    TPSUpdateEssentialValues(TaggedNode(OffsetRootNodeIndex));
    TPSUpdateStates();
    if (UseExperimentalStateMachine)
    {
        TPSUpdateMovementDirection();
        TPSUpdateTargetRotation();
    }
}

bool UTPSAnimInstance::TPSPlayLand() const
{
    return EnumIs(TEXT("MovementMode"), TEXT("OnGround")) && EnumIs(TEXT("MovementMode_LastFrame"), TEXT("InAir"));
}

bool UTPSAnimInstance::TPSPlayMovingLand() const
{
    return TPSPlayLand() && FMath::Abs(float(TPSGetTrajectoryTurnAngle())) <= 120.0;
}

bool UTPSAnimInstance::TPSShouldSearchGaitTransitions() const
{
    return EnumIs(TEXT("MovementMode"), TEXT("OnGround"))
        && EnumIs(TEXT("Stance"), TEXT("Stand"))
        && EnumIs(TEXT("MovementState"), TEXT("Moving"))
        && EnumIs(TEXT("MovementState_LastFrame"), TEXT("Moving"))
        && SampleEnumChanged(TEXT("Gait"), TEXT("Gait_LastFrame"));
}

void UTPSAnimInstance::TPSUpdateMotionMatching(const FAnimNodeReference& Node)
{
    ValidDatabases.Reset();
    FChooserEvaluationContext Context(this);
    UChooserTable::EvaluateChooser(Context, DatabaseChooser, FObjectChooserBase::FObjectChooserIteratorCallback::CreateLambda(
        [this](UObject* Result)
        {
            if (auto* Database = Cast<UPoseSearchDatabase>(Result))
            { ValidDatabases.Add(Database); return FObjectChooserBase::EIteratorStatus::Continue; }
            return FObjectChooserBase::EIteratorStatus::Failed;
        }));
    EAnimNodeReferenceConversionResult Conversion;
    const auto Reference = UMotionMatchingAnimNodeLibrary::ConvertToMotionMatchingNode(Node, Conversion);
    if (Conversion == EAnimNodeReferenceConversionResult::Succeeded)
    {
        TArray<UPoseSearchDatabase*> Databases;
        for (UPoseSearchDatabase* Database : ValidDatabases) Databases.Add(Database);
        UMotionMatchingAnimNodeLibrary::SetDatabasesToSearch(Reference, Databases, TPSGetMMInterruptMode());
        SearchedHeldPose = HeldPose;
    }
}

void UTPSAnimInstance::TPSOnStateEntry(uint8 StateMachineState, bool ForceBlend, bool CaptureTargetRotation)
{
    if (CaptureTargetRotation) TargetRotationOnTransitionStart = TargetRotation;
    TPSSetBlendStackAnimFromChooser(StateMachineState, ForceBlend);
}

void UTPSAnimInstance::TPSSetBlendStackAnimFromChooser(uint8 StateMachineState, bool ForceBlend)
{
    if (const FEnumBinding* State = EnumBindings.Find(TEXT("StateMachineState")))
        State->Property->SetPropertyValue_InContainer(this, StateMachineState);
    void* Inputs = BlendStackInputsProperty ? BlendStackInputsProperty->ContainerPtrToValuePtr<void>(this) : nullptr;
    if (Inputs && PreviousBlendInputsProperty && PreviousBlendInputsProperty->Struct == BlendStackInputsProperty->Struct)
        PreviousBlendInputsProperty->CopyCompleteValue(PreviousBlendInputsProperty->ContainerPtrToValuePtr<void>(this), Inputs);
    NoValidAnim = false;
    TPSSetNotifyTransitionReTransition(false);
    TPSSetNotifyTransitionToLoop(false);
    ValidAnims.Reset();
    if (!StateAnimationChooser || !ChooserOutputSchema || !Inputs) { NoValidAnim = true; return; }

    FStructOnScope OutputStorage(ChooserOutputSchema);
    void* Output = OutputStorage.GetStructMemory();
    FChooserEvaluationContext Context(this);
    Context.AddStructViewParam(FStructView(ChooserOutputSchema, static_cast<uint8*>(Output)));
    UChooserTable::EvaluateChooser(Context, StateAnimationChooser, FObjectChooserBase::FObjectChooserIteratorCallback::CreateLambda(
        [this](UObject* Result)
        {
            if (auto* Animation = Cast<UAnimationAsset>(Result))
            { ValidAnims.Add(Animation); return FObjectChooserBase::EIteratorStatus::Continue; }
            return FObjectChooserBase::EIteratorStatus::Failed;
        }));
    if (ValidAnims.IsEmpty()) { NoValidAnim = true; return; }
    UAnimationAsset* Selected = ValidAnims[0];
    double StartTime = Number(ChooserOutputFields.FindRef(TEXT("StartTime")), Output);
    SetNumber(BlendInputFields.FindRef(TEXT("BlendTime")), Inputs, Number(ChooserOutputFields.FindRef(TEXT("BlendTime")), Output));
    auto* ProfileName = CastField<FNameProperty>(ChooserOutputFields.FindRef(TEXT("BlendProfile")));
    SetObject(BlendInputFields.FindRef(TEXT("BlendProfile")), Inputs,
        const_cast<UBlendProfile*>(GetBlendProfileByName(ProfileName ? ProfileName->GetPropertyValue_InContainer(Output) : NAME_None)));
    FProperty* TagsFrom = ChooserOutputFields.FindRef(TEXT("Tags"));
    FProperty* TagsTo = BlendInputFields.FindRef(TEXT("Tags"));
    if (TagsFrom && TagsTo && TagsTo->SameType(TagsFrom))
        TagsTo->CopyCompleteValue(TagsTo->ContainerPtrToValuePtr<void>(Inputs), TagsFrom->ContainerPtrToValuePtr<void>(Output));
    // These fields are written before the MM search/cost rejection, as in the source graph.
    SetObject(BlendInputFields.FindRef(TEXT("Anim")), Inputs, Selected);
    SetBool(BlendInputFields.FindRef(TEXT("Loop")), Inputs, IsLooping(Selected));
    SetNumber(BlendInputFields.FindRef(TEXT("StartTime")), Inputs, StartTime);
    const auto* UseMM = CastField<FBoolProperty>(ChooserOutputFields.FindRef(TEXT("UseMM")));
    if (UseMM && UseMM->GetPropertyValue_InContainer(Output))
    {
        TArray<UObject*> SearchAssets;
        for (UAnimationAsset* Animation : ValidAnims) SearchAssets.Add(Animation);
        FStructOnScope ResultStorage(FPoseSearchBlueprintResult::StaticStruct());
        auto& Result = *reinterpret_cast<FPoseSearchBlueprintResult*>(ResultStorage.GetStructMemory());
        FStructOnScope ContinuingStorage(FPoseSearchContinuingProperties::StaticStruct());
        FStructOnScope FutureStorage(FPoseSearchFutureProperties::StaticStruct());
        UPoseSearchLibrary::MotionMatch(this, SearchAssets, TEXT("PoseHistory"),
            *reinterpret_cast<FPoseSearchContinuingProperties*>(ContinuingStorage.GetStructMemory()),
            *reinterpret_cast<FPoseSearchFutureProperties*>(FutureStorage.GetStructMemory()), Result);
        SetNumber(SearchCostProperty, this, Result.SearchCost);
        Selected = Cast<UAnimationAsset>(Result.SelectedAnim.Get());
        const double Limit = Number(ChooserOutputFields.FindRef(TEXT("MMCostLimit")), Output);
        if (!Selected || (Limit > 0. && Result.SearchCost > Limit)) { NoValidAnim = true; return; }
        SetObject(BlendInputFields.FindRef(TEXT("Anim")), Inputs, Selected);
        SetBool(BlendInputFields.FindRef(TEXT("Loop")), Inputs, IsLooping(Selected));
        SetNumber(BlendInputFields.FindRef(TEXT("StartTime")), Inputs, Result.SelectedTime);
    }
    if (ForceBlend)
    {
        EAnimNodeReferenceConversionResult Conversion;
        const auto Reference = UBlendStackAnimNodeLibrary::ConvertToBlendStackNode(TaggedNode(BlendStackNodeIndex), Conversion);
        if (Conversion == EAnimNodeReferenceConversionResult::Succeeded) UBlendStackAnimNodeLibrary::ForceBlendNextUpdate(Reference);
    }
}

void UTPSAnimInstance::TPSSetInteractionTransform(FTransform InTransform) { InteractionTransform = InTransform; }
void UTPSAnimInstance::SetInteractionTransform_Implementation(const FTransform& Value) { TPSSetInteractionTransform(Value); }
FTransform UTPSAnimInstance::GetInteractionTransform_Implementation() const { return TPSGetInteractionTransform(); }
FPoseHistoryReference UTPSAnimInstance::GetPoseHistory_Implementation() const { return TPSGetPoseHistory(); }
void UTPSAnimInstance::SetNotifyTransitionReTransition_Implementation(bool Value) { TPSSetNotifyTransitionReTransition(Value); }
void UTPSAnimInstance::SetNotifyTransitionToLoop_Implementation(bool Value) { TPSSetNotifyTransitionToLoop(Value); }
FTransformTrajectory UTPSAnimInstance::GetTrajectory_Implementation() const { return TPSGetTrajectory(); }
ETPSGait UTPSAnimInstance::GetGait_Implementation() const
{
    // The asset enum's serialized ordinals are not the native enum's type contract.
    if (EnumIs(TEXT("Gait"), TEXT("Sprint"))) return ETPSGait::Sprint;
    if (EnumIs(TEXT("Gait"), TEXT("Run"))) return ETPSGait::Run;
    return ETPSGait::Walk;
}
void UTPSAnimInstance::TPSSetNotifyTransitionReTransition(bool Value) { SetBool(NotifyReTransitionProperty, this, Value); }
void UTPSAnimInstance::TPSSetNotifyTransitionToLoop(bool Value) { SetBool(NotifyToLoopProperty, this, Value); }
uint8 UTPSAnimInstance::TPSGetGait() const
{
    const FEnumBinding* Binding = EnumBindings.Find(TEXT("Gait"));
    return Binding ? Binding->Property->GetPropertyValue_InContainer(this) : 0;
}

FPoseHistoryReference UTPSAnimInstance::TPSGetPoseHistory() const
{
    // Default objects and inactive/reinstanced branches can contain a collector
    // whose history has not been allocated. The engine reference getter asserts
    // in that case, so use its nullable pointer query before returning a reference.
    if (IsTemplate() || !IsInitialized() || PoseHistoryNodeIndex == INDEX_NONE) return {};
    const auto* Collector = TaggedNode(PoseHistoryNodeIndex).GetAnimNodePtr<FAnimNode_PoseSearchHistoryCollector_Base>();
    return Collector && Collector->GetPoseHistoryPtr() ? Collector->GetPoseHistoryReference() : FPoseHistoryReference{};
}

bool UTPSAnimInstance::SampleEnumChanged(FName Current, FName Previous) const
{
    const FEnumBinding* A = EnumBindings.Find(Current);
    const FEnumBinding* B = EnumBindings.Find(Previous);
    return A && B && A->Property->GetPropertyValue_InContainer(this) != B->Property->GetPropertyValue_InContainer(this);
}

bool UTPSAnimInstance::BlendHasTag(FName Tag) const
{
    if (!BlendStackInputsProperty || !BlendStackTagsProperty) return false;
    const void* Inputs = BlendStackInputsProperty->ContainerPtrToValuePtr<void>(this);
    FScriptArrayHelper Tags(BlendStackTagsProperty, BlendStackTagsProperty->ContainerPtrToValuePtr<void>(Inputs));
    for (int32 I = 0; I < Tags.Num(); ++I)
        if (*reinterpret_cast<const FName*>(Tags.GetRawPtr(I)) == Tag) return true;
    return false;
}

bool UTPSAnimInstance::TPSEvaluateStateTransition(int32 Rule, double ElapsedTime, bool AnimationAlmostComplete) const
{
    switch (Rule)
    {
    case 0: case 16: return TPSIsMoving();
    case 1: case 17: return !TPSIsMoving();
    case 18: return AnimationAlmostComplete && ElapsedTime > 0.;
    case 22: return NoValidAnim || IsBlendStackLoop();
    case 4: return SampleEnumChanged(TEXT("Stance"), TEXT("Stance_LastFrame")) && ElapsedTime > 0.;
    case 12: return TPSIsPivoting() && ElapsedTime > 0. && (ElapsedTime > 0. || !BlendHasTag(TEXT("Pivot")));
    case 19: return (SampleEnumChanged(TEXT("Stance"), TEXT("Stance_LastFrame"))
        || SampleEnumChanged(TEXT("MovementDirection"), TEXT("MovementDirectionLastFrame"))
        || SampleEnumChanged(TEXT("Gait"), TEXT("Gait_LastFrame"))) && ElapsedTime > 0.;
    case 20: return TPSIsPivoting() && ElapsedTime > (BlendHasTag(TEXT("Pivot")) || BlendHasTag(TEXT("Start")) ? .5 : 0.);
    case 24: return EnumIs(TEXT("MovementMode"), TEXT("InAir"));
    case 15: return EnumIs(TEXT("MovementMode"), TEXT("OnGround"));
    case 26: return TPSShouldTurnInPlace() && (!BlendHasTag(TEXT("TurnInPlace")) || ElapsedTime > .75);
    case 21: return FMath::Abs(float((TargetRotation - TargetRotationOnTransitionStart).GetNormalized().Yaw)) > 90.
        && ElapsedTime > 0. && ElapsedTime < .5 && (BlendHasTag(TEXT("Pivot")) || BlendHasTag(TEXT("Start")));
    case 6: return ElapsedTime > 3.;
    case 23: return NotifyReTransitionProperty && NotifyReTransitionProperty->GetPropertyValue_InContainer(this);
    case 10: return NotifyToLoopProperty && NotifyToLoopProperty->GetPropertyValue_InContainer(this);
    default: return false;
    }
}

void UTPSAnimInstance::TPSOnUpdateMotionMatching(const FAnimUpdateContext&, const FAnimNodeReference& Node)
{
    TPSUpdateMotionMatching(Node);
}

void UTPSAnimInstance::TPSOnMotionMatchingStateUpdated(const FAnimUpdateContext&, const FAnimNodeReference& Node)
{
    TPSUpdateMotionMatchingPostSelection(Node);
}

void UTPSAnimInstance::TPSOnUpdateTransitionToLocomotion(const FAnimUpdateContext&, const FAnimNodeReference&)
{
    TPSUpdateTransitionTargetRotation();
}

void UTPSAnimInstance::EnterNamedState(FName State, bool ForceBlend, bool CaptureTargetRotation)
{
    // Resolve the authored enum by its cached label, independent of serialized ordinals.
    const FEnumBinding* Binding = EnumBindings.Find(TEXT("StateMachineState"));
    const uint8* Value = Binding ? Binding->Entries.Find(State) : nullptr;
    if (Value)
    {
        TPSOnStateEntry(*Value, ForceBlend, CaptureTargetRotation);
    }
}

void UTPSAnimInstance::TPSOnStateEntryIdleLoop(const FAnimUpdateContext&, const FAnimNodeReference&)
{
    EnterNamedState(TEXT("IdleLoop"), false, false);
}

void UTPSAnimInstance::TPSOnStateEntryTransitionToIdle(const FAnimUpdateContext&, const FAnimNodeReference&)
{
    EnterNamedState(TEXT("TransitionToIdleLoop"), true, false);
}

void UTPSAnimInstance::TPSOnStateEntryLocomotionLoop(const FAnimUpdateContext&, const FAnimNodeReference&)
{
    EnterNamedState(TEXT("LocomotionLoop"), false, true);
}

void UTPSAnimInstance::TPSOnStateEntryTransitionToLocomotion(const FAnimUpdateContext&, const FAnimNodeReference&)
{
    EnterNamedState(TEXT("TransitionToLocomotionLoop"), true, true);
}

void UTPSAnimInstance::TPSOnStateEntryInAirLoop(const FAnimUpdateContext&, const FAnimNodeReference&)
{
    EnterNamedState(TEXT("InAirLoop"), false, false);
}

void UTPSAnimInstance::TPSOnStateEntryTransitionToInAir(const FAnimUpdateContext&, const FAnimNodeReference&)
{
    EnterNamedState(TEXT("TransitionToInAirLoop"), true, false);
}

void UTPSAnimInstance::TPSOnStateEntryIdleBreak(const FAnimUpdateContext&, const FAnimNodeReference&)
{
    EnterNamedState(TEXT("IdleBreak"), true, false);
}

void UTPSAnimInstance::TPSOnStateEntrySlideLoop(const FAnimUpdateContext&, const FAnimNodeReference&)
{
    EnterNamedState(TEXT("SlideLoop"), false, false);
}

void UTPSAnimInstance::TPSOnStateEntryTransitionToSlide(const FAnimUpdateContext&, const FAnimNodeReference&)
{
    EnterNamedState(TEXT("TransitionToSlideLoop"), true, false);
}

bool UTPSAnimInstance::TPSIsCurrentAnimationAlmostComplete() const
{
    return TPSIsAnimationAlmostComplete(TaggedNode(BlendStackNodeIndex));
}
