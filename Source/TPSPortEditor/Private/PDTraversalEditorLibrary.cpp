#include "PDTraversalEditorLibrary.h"
#include "Traversal/PDTraversalPoseChannels.h"
#include "Traversal/PDAnimNotifyState_TraversalBlendOut.h"
#include "Traversal/PDTraversalComponent.h"
#include "Traversal/PDGA_Traversal.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "AbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Chooser.h"
#include "TPSAnimInstance.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchDerivedData.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"

int32 UPDTraversalEditorLibrary::PrepareTraversalChooser(UChooserTable* Chooser)
{
    if (!Chooser) return -1;
    Chooser->Compile(true);
    TArray<UObject*> Objects;
    GetObjectsWithOuter(Chooser, Objects, EGetObjectsFlags::IncludeNestedObjects);
    int32 Count = 0;
    for (UObject* Object : Objects) if (auto* Database = Cast<UPoseSearchDatabase>(Object))
    {
        using namespace UE::PoseSearch;
        if (FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Database,
            ERequestAsyncBuildFlag::NewRequest | ERequestAsyncBuildFlag::WaitForCompletion) != EAsyncBuildIndexResult::Success) return -1;
        ++Count;
    }
    return Count;
}
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FString UPDTraversalEditorLibrary::DescribeEnum(UEnum* Enum)
{
    TArray<TSharedPtr<FJsonValue>> Values;
    if (Enum) for (int32 I=0; I<Enum->NumEnums(); ++I)
    {
        auto Entry = MakeShared<FJsonObject>();
        Entry->SetNumberField(TEXT("value"), Enum->GetValueByIndex(I));
        Entry->SetStringField(TEXT("name"), Enum->GetNameStringByIndex(I));
        Entry->SetStringField(TEXT("display"), Enum->GetDisplayNameTextByIndex(I).ToString());
        Values.Add(MakeShared<FJsonValueObject>(Entry));
    }
    FString Text; auto Writer = TJsonWriterFactory<>::Create(&Text); FJsonSerializer::Serialize(Values, Writer); return Text;
}
bool UPDTraversalEditorLibrary::UseNativePoseQuery(UBlueprint* Blueprint, bool bHeading)
{
    if (!Blueprint || !Blueprint->GetPathName().StartsWith(TEXT("/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/MotionMatchingData/Channels/PSC_Traversal_"))) return false;
    const FName FunctionName = bHeading ? TEXT("BP_GetWorldRotationFromContext") : TEXT("BP_GetWorldPositionFromContext");
    UEdGraph* Function = nullptr;
    for (UEdGraph* Graph : Blueprint->FunctionGraphs) if (Graph && Graph->GetFName() == FunctionName) Function = Graph;
    UClass* Native = bHeading ? UPDTraversalHeadingChannel::StaticClass() : UPDTraversalPositionChannel::StaticClass();
    if (!Function) return Blueprint->ParentClass == Native;
    if (Function->Nodes.Num() != (bHeading ? 6 : 5)) return false;
    Blueprint->Modify();
    Blueprint->ParentClass = Native;
    FBlueprintEditorUtils::RemoveGraph(Blueprint, Function, EGraphRemoveFlags::None);
    FBlueprintEditorUtils::RefreshAllNodes(Blueprint);
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
    FCompilerResultsLog Results;
    FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None, &Results);
    if (Results.NumErrors || Blueprint->Status == BS_Error) return false;
    Blueprint->MarkPackageDirty(); return true;
}

int32 UPDTraversalEditorLibrary::UseNativeBlendOutNotify(const TArray<UAnimMontage*>& Montages, UBlueprint* LegacyNotify)
{
    if (!LegacyNotify || !LegacyNotify->GeneratedClass) return -1;
    UClass* Legacy = LegacyNotify->GeneratedClass;
    auto* Condition = FindFProperty<FByteProperty>(Legacy, TEXT("BlendOutCondition"));
    auto* Time = FindFProperty<FNumericProperty>(Legacy, TEXT("BlendOutTime"));
    auto* Profile = FindFProperty<FNameProperty>(Legacy, TEXT("BlendProfile"));
    if (!Condition || !Condition->Enum || !Time || !Time->IsFloatingPoint() || !Profile) return -1;
    const TArray<FString> Labels = {TEXT("Force Blend Out"), TEXT("With Movement Input"), TEXT("If Falling")};
    for (int32 I=0; I<Labels.Num(); ++I)
        if (Condition->Enum->GetDisplayNameTextByValue(I).ToString() != Labels[I]) return -1;
    int32 Changed = 0;
    for (UAnimMontage* Montage : Montages)
    {
        if (!Montage || !Montage->GetPathName().StartsWith(TEXT("/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/Traversal/"))) return -1;
        for (FAnimNotifyEvent& Event : Montage->Notifies)
        {
            UAnimNotifyState* Old = Event.NotifyStateClass;
            if (!Old || !Old->IsA(Legacy)) continue;
            const uint8 Value = Condition->GetPropertyValue_InContainer(Old);
            const float Seconds = Time->GetFloatingPointPropertyValue(Time->ContainerPtrToValuePtr<void>(Old));
            if (Value > 2 || !FMath::IsFinite(Seconds) || Seconds < 0.f) return -1;
            Montage->Modify();
            auto* Notify = NewObject<UPDAnimNotifyState_TraversalBlendOut>(Montage, NAME_None, RF_Transactional);
            Notify->BlendOutCondition = EPDTraversalBlendOutCondition(Value);
            Notify->BlendOutTime = Seconds;
            Notify->BlendProfile = Profile->GetPropertyValue_InContainer(Old);
            Event.NotifyStateClass = Notify;
            Event.NotifyName = TEXT("PADO Traversal Blend Out");
            Montage->MarkPackageDirty(); ++Changed;
        }
    }
    return Changed;
}

bool UPDTraversalEditorLibrary::InjectJump(ACharacter* Character, bool bPressed)
{
    APlayerController* PC = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
    ULocalPlayer* Player = PC ? PC->GetLocalPlayer() : nullptr;
    auto* Input = Player ? Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
    FObjectPropertyBase* Field = PC ? FindFProperty<FObjectPropertyBase>(PC->GetClass(), TEXT("JumpAction")) : nullptr;
    UInputAction* Action = Field ? Cast<UInputAction>(Field->GetObjectPropertyValue_InContainer(PC)) : nullptr;
    if (!Input || !Action) return false;
    Input->InjectInputForAction(Action, FInputActionValue(bPressed), {}, {});
    return true;
}
FString UPDTraversalEditorLibrary::CaptureTraversalState(ACharacter* Character)
{
    auto Result = MakeShared<FJsonObject>();
    if (Character)
    {
        auto* Component = Character->FindComponentByClass<UPDTraversalComponent>();
        const auto State = Component ? Component->GetTraversalState() : FPDTraversalState{};
        Result->SetBoolField(TEXT("active"), Component && Component->IsTraversing());
        Result->SetBoolField(TEXT("jump_consumed"), Component && Component->IsJumpConsumed());
        Result->SetNumberField(TEXT("jump_count"), Character->JumpCurrentCount);
        Result->SetNumberField(TEXT("sequence"), State.Sequence);
        Result->SetStringField(TEXT("action"), StaticEnum<EPDTraversalAction>()->GetNameStringByValue(int64(State.Action)));
        Result->SetStringField(TEXT("montage"), State.Montage ? State.Montage->GetName() : TEXT(""));
        Result->SetNumberField(TEXT("movement_mode"), Character->GetCharacterMovement()->MovementMode);
        const FFindFloorResult& Floor = Character->GetCharacterMovement()->CurrentFloor;
        Result->SetBoolField(TEXT("walkable_floor"), Floor.IsWalkableFloor());
        Result->SetNumberField(TEXT("floor_distance"), Floor.GetDistanceToFloor());
        Result->SetNumberField(TEXT("capsule_feet_z"), Character->GetActorLocation().Z - Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
        Result->SetNumberField(TEXT("ignored_components"), Character->GetCapsuleComponent()->GetMoveIgnoreComponents().Num());
        const FVector Location = Character->GetActorLocation(), Velocity = Character->GetVelocity();
        Result->SetNumberField(TEXT("x"), Location.X); Result->SetNumberField(TEXT("y"), Location.Y); Result->SetNumberField(TEXT("z"), Location.Z);
        Result->SetNumberField(TEXT("vz"), Velocity.Z);
        const FVector Received = Character->GetReplicatedMovement().Location;
        Result->SetNumberField(TEXT("replicated_x"), Received.X); Result->SetNumberField(TEXT("replicated_y"), Received.Y); Result->SetNumberField(TEXT("replicated_z"), Received.Z);
        Result->SetBoolField(TEXT("movement_tick"), Character->GetCharacterMovement()->IsComponentTickEnabled());
        Result->SetBoolField(TEXT("animation_paused"), Character->GetMesh()->bPauseAnims);
        Result->SetBoolField(TEXT("network_root_motion"), Character->IsPlayingNetworkedRootMotionMontage());
        Result->SetBoolField(TEXT("was_simulating_root_motion"), Character->GetCharacterMovement()->bWasSimulatingRootMotion);
        const UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
        Result->SetStringField(TEXT("current_montage"), GetNameSafe(Anim ? Anim->GetCurrentActiveMontage() : nullptr));
        if (const UTPSAnimInstance* TPSAnim = Cast<UTPSAnimInstance>(Anim))
        {
            Result->SetBoolField(TEXT("just_landed"), TPSAnim->TPSState.bJustLanded);
            Result->SetBoolField(TEXT("just_landed_light"), TPSAnim->TPSJustLandedLight());
            Result->SetBoolField(TEXT("just_landed_heavy"), TPSAnim->TPSJustLandedHeavy());
        }
        Result->SetNumberField(TEXT("montage_position"), Anim && State.Montage ? Anim->Montage_GetPosition(State.Montage) : -1.f);
        Result->SetNumberField(TEXT("foot_l_z"), Character->GetMesh()->GetSocketLocation(TEXT("foot_l")).Z);
        Result->SetNumberField(TEXT("foot_r_z"), Character->GetMesh()->GetSocketLocation(TEXT("foot_r")).Z);
        const FStructProperty* RepStateProperty = Component ? FindFProperty<FStructProperty>(Component->GetClass(), TEXT("ReplicatedState")) : nullptr;
        const FPDTraversalState* RepState = RepStateProperty ? RepStateProperty->ContainerPtrToValuePtr<FPDTraversalState>(Component) : nullptr;
        Result->SetBoolField(TEXT("replicated_active"), RepState && RepState->bActive);
        Result->SetBoolField(TEXT("replicated_completed"), RepState && RepState->bCompleted);
        if (APDCharacterBase* Body = Cast<APDCharacterBase>(Character))
        {
            Result->SetBoolField(TEXT("alive"), Body->IsAlive());
            if (UAbilitySystemComponent* ASC = Body->GetAbilitySystemComponent())
            {
                Result->SetNumberField(TEXT("hands_blocked"), ASC->GetGameplayTagCount(TAG_PD_State_HandsBlocked));
                int32 Count = 0, ActiveCount = 0;
                for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
                    if (Spec.Ability && Spec.Ability->IsA(UPDGA_Traversal::StaticClass())) { ++Count; ActiveCount += Spec.ActiveCount; }
                Result->SetNumberField(TEXT("traversal_abilities"), Count);
                Result->SetNumberField(TEXT("active_traversal_abilities"), ActiveCount);
            }
        }
    }
    FString Text; auto Writer = TJsonWriterFactory<>::Create(&Text); FJsonSerializer::Serialize(Result, Writer); return Text;
}

FString UPDTraversalEditorLibrary::DescribeTraversalCandidate(ACharacter* Character)
{
    auto Result = MakeShared<FJsonObject>();
    auto* Component = Character ? Character->FindComponentByClass<UPDTraversalComponent>() : nullptr;
    if (Component)
    {
        FPDTraversalState Candidate;
        Result->SetBoolField(TEXT("valid"), Component->BuildPlan(Character->GetActorForwardVector(), Candidate));
        Result->SetNumberField(TEXT("height"), Candidate.Height);
        Result->SetNumberField(TEXT("depth"), Candidate.Depth);
        Result->SetBoolField(TEXT("back_ledge"), Candidate.bHasBackLedge);
        Result->SetBoolField(TEXT("back_floor"), Candidate.bHasBackFloor);
        Result->SetStringField(TEXT("obstacle"), GetNameSafe(Candidate.Obstacle));
        Result->SetStringField(TEXT("montage"), GetNameSafe(Candidate.Montage));
        Result->SetNumberField(TEXT("action"), int32(Candidate.Action));
        Result->SetNumberField(TEXT("start_time"), Candidate.StartTime);
        Result->SetStringField(TEXT("direction"), Character->GetActorForwardVector().ToString());
    }
    FString Text; auto Writer = TJsonWriterFactory<>::Create(&Text); FJsonSerializer::Serialize(Result, Writer); return Text;
}
