#include "Traversal/PDTraversalComponent.h"
#include "Traversal/PDTraversalDefinition.h"
#include "Traversal/PDTraversalWindow.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "AnimationWarpingLibrary.h"
#include "Chooser.h"
#include "ChooserPropertyAccess.h"
#include "MotionWarpingComponent.h"
#include "TPSAnimInstance.h"
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace PDTraversalSelection
{
FProperty* Field(UStruct* Schema, FName Name)
{
    if (!Schema) return nullptr;
    FProperty* Found = nullptr;
    for (TFieldIterator<FProperty> It(Schema); It; ++It)
        if (It->GetFName() == Name || It->GetName().StartsWith(Name.ToString() + TEXT("_")))
        { if (Found) return nullptr; Found = *It; }
    return Found;
}
UEnum* Enum(FProperty* P)
{
    if (auto* E = CastField<FEnumProperty>(P)) return E->GetEnum();
    if (auto* B = CastField<FByteProperty>(P)) return B->Enum;
    return nullptr;
}
bool SetEnum(FProperty* P, void* Data, int64 Value)
{
    if (auto* E = CastField<FEnumProperty>(P))
    { E->GetUnderlyingProperty()->SetIntPropertyValue(E->ContainerPtrToValuePtr<void>(Data), Value); return true; }
    if (auto* B = CastField<FByteProperty>(P); B && B->Enum)
    { B->SetPropertyValue_InContainer(Data, uint8(Value)); return true; }
    return false;
}
int64 GetEnum(FProperty* P, void* Data)
{
    if (auto* E = CastField<FEnumProperty>(P))
        return E->GetUnderlyingProperty()->GetSignedIntPropertyValue(E->ContainerPtrToValuePtr<void>(Data));
    if (auto* B = CastField<FByteProperty>(P)) return B->GetPropertyValue_InContainer(Data);
    return -1;
}
bool SetNumber(UStruct* S, void* Data, FName Name, double Value)
{
    if (auto* P = CastField<FNumericProperty>(Field(S, Name)); P && P->IsFloatingPoint())
    { P->SetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(Data), Value); return true; }
    return false;
}
bool SetBool(UStruct* S, void* Data, FName Name, bool Value)
{
    if (auto* P = CastField<FBoolProperty>(Field(S, Name))) { P->SetPropertyValue_InContainer(Data, Value); return true; }
    return false;
}
FString Normalize(FString Label) { Label.ReplaceInline(TEXT(" "), TEXT("")); Label.ReplaceInline(TEXT("_"), TEXT("")); return Label; }
}

bool UPDTraversalDefinition::BakeChooserContract()
{
#if WITH_EDITOR
    using namespace PDTraversalSelection;
    if (!GIsEditor || !ChooserInput || !ChooserOutput || !MontageChooser) return false;
    TMap<FName, int64> Values;
    auto Add = [&](UStruct* Schema, FName Member, const FString& Prefix, const TCHAR* Label)
    {
        UEnum* E = Enum(Field(Schema, Member));
        if (!E) return false;
        for (int32 I = 0; I < E->NumEnums(); ++I)
            if (Normalize(E->GetDisplayNameTextByIndex(I).ToString()).Equals(Label, ESearchCase::IgnoreCase))
            { Values.Add(FName(Prefix + Label), E->GetValueByIndex(I)); return true; }
        return false;
    };
    for (const TCHAR* Label : {TEXT("None"), TEXT("Vault"), TEXT("Hurdle"), TEXT("Mantle")})
        if (!Add(ChooserOutput, TEXT("ActionType"), TEXT("Action."), Label)) return false;
    for (const TCHAR* Label : {TEXT("OnGround"), TEXT("InAir")})
        if (!Add(ChooserInput, TEXT("MovementMode"), TEXT("Movement."), Label)) return false;
    for (const TCHAR* Label : {TEXT("Walk"), TEXT("Run"), TEXT("Sprint")})
        if (!Add(ChooserInput, TEXT("Gait"), TEXT("Gait."), Label)) return false;
    Modify(); ChooserEnumValues = MoveTemp(Values); MarkPackageDirty(); return true;
#else
    return false;
#endif
}

bool UPDTraversalComponent::SetWindowMontage(FPDTraversalState& Plan, const TCHAR*& Failure)
{
    UAnimMontage* Montage = IsValid(Plan.Window) ? Plan.Window->TraversalMontage.LoadSynchronous() : nullptr;
    if (!Montage || !Montage->HasRootMotion() || !FMath::IsFinite(Montage->RateScale) || Montage->RateScale <= 0
        || !FMath::IsFinite(Montage->GetPlayLength()) || Montage->GetPlayLength() <= 0)
    { Failure = TEXT("window-montage"); return false; }
    TArray<FMotionWarpingWindowData> Windows;
    UMotionWarpingUtilities::GetMotionWarpingWindowsForWarpTargetFromAnimation(Montage, TEXT("FrontLedge"), Windows);
    if (Windows.IsEmpty()) { Failure = TEXT("window-montage-warp"); return false; }
    Windows.Reset();
    UMotionWarpingUtilities::GetMotionWarpingWindowsForWarpTargetFromAnimation(Montage, TEXT("BackFloor"), Windows);
    if (Windows.IsEmpty()) { Failure = TEXT("window-montage-warp"); return false; }
    // An authored window requests a hurdle directly. The automatic chooser retains
    // ownership of action selection for geometry outside authored regions.
    Plan.Action = EPDTraversalAction::Hurdle;
    Plan.Montage = Montage;
    Plan.StartTime = 0;
    Plan.PlayRate = 1;
    return true;
}

bool UPDTraversalComponent::SelectMontage(FPDTraversalState& Plan) const
{
    using namespace PDTraversalSelection;
    const ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner());
    UTPSAnimInstance* Anim = Character && Character->GetMesh() ? Cast<UTPSAnimInstance>(Character->GetMesh()->GetAnimInstance()) : nullptr;
    if (!Definition || !Definition->MontageChooser || !Definition->ChooserInput || !Definition->ChooserOutput || !Anim)
    { UE_LOG(LogPDTraversal, Verbose, TEXT("Selection context missing anim=%s"), *GetNameSafe(Anim)); return false; }
    FStructOnScope Input(Definition->ChooserInput), Output(Definition->ChooserOutput);
    void* Data = Input.GetStructMemory(); UScriptStruct* Schema = Definition->ChooserInput;
    // Authoritative movement remains valid when a dedicated server is not rendering an AnimBP.
    const UTPSCharacterMovementComponent* Movement = Character->GetTPSMovement();
    if (!Movement) return false;
    auto SetMapped = [&](FName Member, FName Key)
    {
        const int64* Value = Definition->ChooserEnumValues.Find(Key);
        return Value && SetEnum(Field(Schema, Member), Data, *Value);
    };
    const FName GaitKey = Movement->IsSprinting() ? TEXT("Gait.Sprint")
        : (Character->bIsCrouched || Movement->IsAiming() || Movement->IsWalkingRequested()) ? TEXT("Gait.Walk") : TEXT("Gait.Run");
    if (!SetMapped(TEXT("ActionType"), TEXT("Action.None"))
        || !SetMapped(TEXT("MovementMode"), Movement->IsFalling() ? TEXT("Movement.InAir") : TEXT("Movement.OnGround"))
        || !SetMapped(TEXT("Gait"), GaitKey)
        || !SetBool(Schema, Data, TEXT("HasFrontLedge"), true)
        || !SetBool(Schema, Data, TEXT("HasBackLedge"), Plan.bHasBackLedge)
        || !SetBool(Schema, Data, TEXT("HasBackFloor"), Plan.bHasBackFloor)
        || !SetNumber(Schema, Data, TEXT("ObstacleHeight"), Plan.Height)
        || !SetNumber(Schema, Data, TEXT("ObstacleDepth"), Plan.Depth)
        || !SetNumber(Schema, Data, TEXT("BackLedgeHeight"), Plan.BackHeight)
        || !SetNumber(Schema, Data, TEXT("DistanceToLedge"), FVector::Distance(Character->GetMesh()->GetComponentLocation(), Plan.FrontLedge))
        || !SetNumber(Schema, Data, TEXT("Speed"), Character->GetVelocity().Size2D()))
    { UE_LOG(LogPDTraversal, Verbose, TEXT("Selection input contract invalid")); return false; }
    FStructProperty* History = CastField<FStructProperty>(Field(Schema, TEXT("PoseHistory")));
    if (!History || History->Struct != FPoseHistoryReference::StaticStruct())
    { UE_LOG(LogPDTraversal, Verbose, TEXT("Selection history contract invalid")); return false; }
    const FPoseHistoryReference PoseHistory = Anim->TPSGetPoseHistory();
    History->CopyCompleteValue(History->ContainerPtrToValuePtr<void>(Data), &PoseHistory);
    Anim->TPSSetInteractionTransform(FTransform(FRotationMatrix::MakeFromZ(Plan.FrontNormal).ToQuat(), Plan.FrontLedge));
    FChooserEvaluationContext Context;
    Context.AddObjectParam(Anim);
    Context.AddStructViewParam(FStructView(Definition->ChooserInput, Input.GetStructMemory()));
    Context.AddStructViewParam(FStructView(Definition->ChooserOutput, Output.GetStructMemory()));
    UObject* Selected = nullptr;
    UChooserTable::EvaluateChooser(Context, Definition->MontageChooser,
        FObjectChooserBase::FObjectChooserIteratorCallback::CreateLambda([&](UObject* Object)
        { Selected = Object; return FObjectChooserBase::EIteratorStatus::Stop; }));
    Plan.Montage = Cast<UAnimMontage>(Selected);
    FNumericProperty* Time = CastField<FNumericProperty>(Field(Definition->ChooserOutput, TEXT("MontageStartTime")));
    const int64 ActionValue = GetEnum(Field(Definition->ChooserOutput, TEXT("ActionType")), Output.GetStructMemory());
    Plan.Action = EPDTraversalAction::None;
    for (const auto& Entry : {TPair<FName, EPDTraversalAction>(TEXT("Action.Vault"), EPDTraversalAction::Vault),
        TPair<FName, EPDTraversalAction>(TEXT("Action.Hurdle"), EPDTraversalAction::Hurdle),
        TPair<FName, EPDTraversalAction>(TEXT("Action.Mantle"), EPDTraversalAction::Mantle)})
        if (const int64* Value = Definition->ChooserEnumValues.Find(Entry.Key); Value && *Value == ActionValue) Plan.Action = Entry.Value;
    if (!Time || !Time->IsFloatingPoint() || !Plan.Montage || Plan.Action == EPDTraversalAction::None
        || !Plan.Montage->HasRootMotion() || Plan.Montage->RateScale <= 0.f)
    { UE_LOG(LogPDTraversal, Verbose, TEXT("Selection result invalid object=%s action=%lld mapped=%d"), *GetNameSafe(Selected), ActionValue, int32(Plan.Action)); return false; }
    Plan.StartTime = Time->GetFloatingPointPropertyValue(Time->ContainerPtrToValuePtr<void>(Output.GetStructMemory()));
    return FMath::IsFinite(Plan.StartTime) && Plan.StartTime >= 0.f && Plan.StartTime < Plan.Montage->GetPlayLength()
        && (Plan.Montage->GetPlayLength() - Plan.StartTime) / Plan.Montage->RateScale <= Definition->MaxDuration;
}

bool UPDTraversalComponent::SetWarpTargets(FPDTraversalState& Plan) const
{
    UMotionWarpingComponent* Component = Warping.Get();
    if (!Component || !Plan.Montage || (Plan.bExplicitWindow && !IsValid(Plan.Window))) return false;
    TArray<FMotionWarpingWindowData> FrontWindows;
    UMotionWarpingUtilities::GetMotionWarpingWindowsForWarpTargetFromAnimation(Plan.Montage, TEXT("FrontLedge"), FrontWindows);
    if (FrontWindows.IsEmpty()) return false;
    Component->AddOrUpdateWarpTargetFromLocationAndRotation(TEXT("FrontLedge"), Plan.FrontLedge + FVector(0,0,0.5), (-Plan.FrontNormal).Rotation());
    if (Plan.Action == EPDTraversalAction::Vault || Plan.Action == EPDTraversalAction::Hurdle)
        Component->AddOrUpdateWarpTargetFromLocationAndRotation(TEXT("BackLedge"), Plan.BackLedge, FRotator::ZeroRotator);
    else Component->RemoveWarpTarget(TEXT("BackLedge"));
    if (Plan.Action == EPDTraversalAction::Hurdle)
    {
        FVector Landing = Plan.BackFloor;
        if (!Plan.bExplicitWindow)
        {
            TArray<FMotionWarpingWindowData> Windows;
            float DistanceToBack = 0.f, DistanceToFloor = 0.f;
            FVector LandingAnchor = Plan.BackLedge;
            UMotionWarpingUtilities::GetMotionWarpingWindowsForWarpTargetFromAnimation(Plan.Montage, TEXT("BackLedge"), Windows);
            // Catch hurdles warp directly from FrontLedge to BackFloor; their montage has no BackLedge window.
            // Derive that landing from the authored front window rather than requiring a ground-hurdle layout.
            if (Windows.IsEmpty()) { Windows = FrontWindows; LandingAnchor = Plan.FrontLedge; }
            if (!UAnimationWarpingLibrary::GetCurveValueFromAnimation(Plan.Montage, TEXT("Distance_From_Ledge"), Windows[0].EndTime, DistanceToBack)) return false;
            Windows.Reset();
            UMotionWarpingUtilities::GetMotionWarpingWindowsForWarpTargetFromAnimation(Plan.Montage, TEXT("BackFloor"), Windows);
            if (Windows.IsEmpty() || !UAnimationWarpingLibrary::GetCurveValueFromAnimation(Plan.Montage, TEXT("Distance_From_Ledge"), Windows[0].EndTime, DistanceToFloor)) return false;
            // Preserve GASP's curve-derived landing distance instead of imposing fixed animation metrics.
            Landing = LandingAnchor - Plan.FrontNormal * FMath::Abs(DistanceToFloor - DistanceToBack);
            Landing.Z = Plan.BackFloor.Z;
        }
        if (GetOwner()->HasAuthority() || !ReplicatedState.bActive)
        {
            const ACharacter* Character = Cast<ACharacter>(GetOwner());
            const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
            const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
            if (!Capsule || !Movement) return false;
            FHitResult Floor;
            FCollisionQueryParams Query(SCENE_QUERY_STAT(PDTraversalLanding), false, Character);
            // A window's lintel/upper floor must not replace the already found exit floor.
            const float ClearanceHalfHeight = Plan.bUsesFoldedClearance
                ? FMath::Clamp(Movement->GetCrouchedHalfHeight() * Capsule->GetShapeScale(), Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight())
                : Capsule->GetScaledCapsuleHalfHeight();
            const FVector FloorStart = Plan.Window
                ? FVector(Landing.X, Landing.Y, Plan.BackLedge.Z + ClearanceHalfHeight + Definition->Clearance)
                : Landing + FVector(0,0,Definition->MaxDrop);
            if (!GetWorld()->LineTraceSingleByChannel(Floor, FloorStart, Landing - FVector(0,0,Definition->MaxDrop), Definition->TraceChannel, Query)
                || !Movement->IsWalkable(Floor)) return false;
            Landing.Z = Floor.ImpactPoint.Z;
            FVector ExecutionCenter;
            float Radius = 0.f, HalfHeight = 0.f;
            if (!GetExecutionCapsule(ExecutionCenter, Radius, HalfHeight)) return false;
            const FVector Center = Landing + FVector(0,0,HalfHeight + Definition->Clearance);
            if (GetWorld()->OverlapBlockingTestByChannel(Center, FQuat::Identity, Capsule->GetCollisionObjectType(),
                FCollisionShape::MakeCapsule(Radius, HalfHeight), Query,
                FCollisionResponseParams(Capsule->GetCollisionResponseToChannels()))) return false;
            if (Plan.Window)
            {
                if (!HasWindowLandingRoom(Character, Definition, Plan, Landing, Radius, HalfHeight)) return false;
            }
            Plan.BackFloor = Landing;
        }
        Component->AddOrUpdateWarpTargetFromLocationAndRotation(TEXT("BackFloor"), Plan.BackFloor, FRotator::ZeroRotator);
    }
    else Component->RemoveWarpTarget(TEXT("BackFloor"));
    return true;
}
