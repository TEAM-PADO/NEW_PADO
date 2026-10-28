#include "Traversal/PDTraversalComponent.h"
#include "Traversal/PDTraversalDefinition.h"
#include "Traversal/PDGA_Traversal.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "MotionWarpingComponent.h"
#include "Net/UnrealNetwork.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY(LogPDTraversal);

UPDTraversalComponent::UPDTraversalComponent()
{
    SetIsReplicatedByDefault(true);
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
    PrimaryComponentTick.TickInterval = 0.05f;
}
void UPDTraversalComponent::BeginPlay()
{
    Super::BeginPlay();
    Body = Cast<APDCharacterBase>(GetOwner());
    Warping = GetOwner()->FindComponentByClass<UMotionWarpingComponent>();
    if (Body.IsValid())
    {
        Body->GetCharacterMovement()->AddTickPrerequisiteComponent(this);
        if (UPDHealthComponent* Health = Body->GetHealthComponent())
            Health->OnLifeStateChanged.AddDynamic(this, &ThisClass::OnLifeStateChanged);
    }
    BindAbilitySystem();
    // Initial replication can notify a component before its owner has entered BeginPlay.
    if (!GetOwner()->HasAuthority() && ReplicatedState.bActive) OnRep_State();
}
void UPDTraversalComponent::BindAbilitySystem()
{
    UAbilitySystemComponent* ASC = Body.IsValid() ? Body->GetAbilitySystemComponent() : nullptr;
    if (ASC && ASC->GetAvatarActor() != Body.Get()) ASC = nullptr;
    if (BoundASC.Get() != ASC)
    {
        CancelTraversal();
        if (BoundASC.IsValid() && GetOwner()->HasAuthority() && AbilityHandle.IsValid()) BoundASC->ClearAbility(AbilityHandle);
        AbilityHandle = {}; BoundASC = ASC;
    }
    if (ASC && AbilityHandle.IsValid())
    {
        const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(AbilityHandle);
        // The PlayerState ASC survives respawn. A replicated old spec must not bind a new body.
        if (!Spec || Spec->SourceObject.Get() != this) AbilityHandle = {};
    }
    if (!ASC || AbilityHandle.IsValid() || !Definition || !Warping.IsValid()) return;
    if (GetOwner()->HasAuthority())
        AbilityHandle = ASC->GiveAbility(FGameplayAbilitySpec(UPDGA_Traversal::StaticClass(), 1, INDEX_NONE, this));
    else for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
        if (Spec.Ability && Spec.Ability->IsA(UPDGA_Traversal::StaticClass()) && Spec.SourceObject.Get() == this)
        { AbilityHandle = Spec.Handle; break; }
}

bool UPDTraversalComponent::GetExecutionCapsule(FVector& Center, float& Radius, float& HalfHeight) const
{
    const APDCharacterBase* Character = Body.Get();
    const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
    const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
    if (!Capsule || !Movement) return false;
    Center = Capsule->GetComponentLocation();
    Radius = Capsule->GetScaledCapsuleRadius();
    HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
    if (Character->bIsCrouched)
    {
        const ACharacter* Defaults = Character->GetClass()->GetDefaultObject<ACharacter>();
        const UCapsuleComponent* StandingCapsule = Defaults ? Defaults->GetCapsuleComponent() : nullptr;
        if (!StandingCapsule) return false;
        const float Scale = Capsule->GetShapeScale();
        Radius = StandingCapsule->GetUnscaledCapsuleRadius() * Scale;
        const float StandingHalfHeight = StandingCapsule->GetUnscaledCapsuleHalfHeight() * Scale;
        // This is CMC's ground/air expansion policy. The current crouch input is untouched.
        if (Movement->bCrouchMaintainsBaseLocation) Center.Z += StandingHalfHeight - HalfHeight;
        HalfHeight = StandingHalfHeight;
    }
    return FMath::IsFinite(Radius) && FMath::IsFinite(HalfHeight) && Radius > 0.f && HalfHeight >= Radius;
}

bool UPDTraversalComponent::CanStandForTraversal() const
{
    const APDCharacterBase* Character = Body.Get();
    if (!Character) return false;
    if (!Character->bIsCrouched) return true;
    FVector Center;
    float Radius = 0.f, HalfHeight = 0.f;
    if (!GetExecutionCapsule(Center, Radius, HalfHeight)) return false;
    // CMC inflates its uncrouch query very slightly. Use the same margin so a low
    // ceiling cannot pass planning with a short capsule and fail after Flying begins.
    const float Inflation = UE_KINDA_SMALL_NUMBER * 10.f;
    if (Character->GetCharacterMovement()->bCrouchMaintainsBaseLocation) Center.Z += Inflation;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PDTraversalStand), false, Character);
    const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
    return !GetWorld()->OverlapBlockingTestByChannel(Center, FQuat::Identity, Capsule->GetCollisionObjectType(),
        FCollisionShape::MakeCapsule(Radius, HalfHeight + Inflation), Query,
        FCollisionResponseParams(Capsule->GetCollisionResponseToChannels()));
}

bool UPDTraversalComponent::BuildPlan(const FVector& RequestedDirection, FPDTraversalState& Plan) const
{
    auto Refuse = [&](const TCHAR* Reason)
    {
        UE_LOG(LogPDTraversal, Verbose, TEXT("Probe refused (%s) body=%s position=%s direction=%s"), Reason,
            *GetNameSafe(GetOwner()), *GetOwner()->GetActorLocation().ToString(), *RequestedDirection.ToString());
        return false;
    };
    const APDCharacterBase* Character = Body.Get();
    if (!Character || !Character->IsAlive() || !Definition || !Warping.IsValid()) return Refuse(TEXT("body"));
    const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
    const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
    if (!Movement || !Capsule || (!Movement->IsMovingOnGround() && !Movement->IsFalling())) return Refuse(TEXT("movement"));
    if (BoundASC.IsValid() && BoundASC->HasMatchingGameplayTag(TAG_PD_State_HandsBlocked)) return Refuse(TEXT("hands"));
    if (RequestedDirection.ContainsNaN() || !FMath::IsFinite(Definition->Reach) || Definition->Reach <= 0.f
        || Definition->MinHeight <= 0.f || Definition->MaxHeight < Definition->MinHeight || Definition->MaxDepth <= 0.f) return Refuse(TEXT("profile"));
    const FVector Direction = FVector(RequestedDirection.X, RequestedDirection.Y, 0).GetSafeNormal();
    if (Direction.IsNearlyZero() || FVector::DotProduct(Direction, Character->GetActorForwardVector().GetSafeNormal2D()) < 0.5f) return Refuse(TEXT("direction"));
    FVector Center;
    float Radius = 0.f, HalfHeight = 0.f;
    if (!GetExecutionCapsule(Center, Radius, HalfHeight) || !CanStandForTraversal()) return Refuse(TEXT("standing-room"));
    const FVector Feet = Center - FVector(0,0,HalfHeight);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PDTraversalProbe), false, Character);
    FHitResult Face;
    // Probe above the step-up band. Ordinary stairs still use CMC rather than parkour.
    const FVector Start = Feet + FVector(0,0,Definition->MinHeight);
    if (!GetWorld()->SweepSingleByChannel(Face, Start, Start + Direction * Definition->Reach, FQuat::Identity,
        Definition->TraceChannel, FCollisionShape::MakeSphere(Definition->ProbeRadius), Query)
        || Face.bStartPenetrating || !Face.GetComponent() || Face.GetComponent()->Mobility != EComponentMobility::Static
        || Face.GetComponent()->IsSimulatingPhysics() || Face.ImpactNormal.Z > 0.3f) return Refuse(TEXT("face"));
    const FVector Forward = -Face.ImpactNormal.GetSafeNormal2D();
    if (FVector::DotProduct(Forward, Direction) < 0.5f) return Refuse(TEXT("approach"));
    FHitResult Top;
    const FVector TopXY = Face.ImpactPoint + Forward * (Definition->ProbeRadius + 1.f);
    if (!GetWorld()->LineTraceSingleByChannel(Top, FVector(TopXY.X,TopXY.Y,Feet.Z + Definition->MaxHeight + 2.f),
        FVector(TopXY.X,TopXY.Y,Feet.Z + Definition->MinHeight - 1.f), Definition->TraceChannel, Query)
        || Top.GetComponent() != Face.GetComponent() || Top.ImpactNormal.Z < Movement->GetWalkableFloorZ()) return Refuse(TEXT("top"));
    const int32 Sequence = Plan.Sequence;
    Plan = {}; Plan.Sequence = Sequence; Plan.Obstacle = Face.GetComponent(); Plan.FrontNormal = -Forward;
    Plan.FrontLedge = FVector(Face.ImpactPoint.X,Face.ImpactPoint.Y,Top.ImpactPoint.Z);
    Plan.Height = Plan.FrontLedge.Z - Feet.Z;
    if (Plan.Height < Definition->MinHeight || Plan.Height > Definition->MaxHeight) return Refuse(TEXT("height"));
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, HalfHeight);
    const FVector FrontRoom = Plan.FrontLedge - Forward * (Radius + Definition->Clearance)
        + FVector(0,0,HalfHeight + Definition->Clearance);
    FHitResult RoomHit;
    if (GetWorld()->SweepSingleByChannel(RoomHit, Center, FrontRoom, FQuat::Identity, Capsule->GetCollisionObjectType(), Shape, Query)) return Refuse(TEXT("front-room"));
    // A reverse ray finds the far wall of the same static component. Wide platforms are mantle-only.
    FHitResult Back;
    const FVector ReverseEnd = Plan.FrontLedge + Forward * (Definition->ProbeRadius + 1.f) - FVector(0,0,2.f);
    const FVector ReverseStart = ReverseEnd + Forward * Definition->MaxDepth;
    Plan.Depth = Definition->MaxDepth;
    if (GetWorld()->LineTraceSingleByChannel(Back, ReverseStart, ReverseEnd, Definition->TraceChannel, Query)
        && !Back.bStartPenetrating && Back.GetComponent() == Plan.Obstacle)
    {
        Plan.BackLedge = FVector(Back.ImpactPoint.X,Back.ImpactPoint.Y,Plan.FrontLedge.Z);
        Plan.Depth = FVector::Dist2D(Plan.FrontLedge,Plan.BackLedge);
        const FVector BackRoom = Plan.BackLedge + Forward * (Radius + Definition->Clearance)
            + FVector(0,0,HalfHeight + Definition->Clearance);
        if (!GetWorld()->SweepSingleByChannel(RoomHit, FrontRoom, BackRoom, FQuat::Identity, Capsule->GetCollisionObjectType(), Shape, Query))
        {
            Plan.bHasBackLedge = true;
            FHitResult Floor;
            if (GetWorld()->LineTraceSingleByChannel(Floor, BackRoom, BackRoom - FVector(0,0,HalfHeight + Definition->MaxDrop), Definition->TraceChannel, Query)
                && Floor.ImpactNormal.Z >= Movement->GetWalkableFloorZ())
            {
                const FVector FloorCenter = Floor.ImpactPoint + FVector(0,0,HalfHeight + Definition->Clearance);
                if (!GetWorld()->OverlapBlockingTestByChannel(FloorCenter, FQuat::Identity, Capsule->GetCollisionObjectType(), Shape, Query))
                { Plan.bHasBackFloor = true; Plan.BackFloor = Floor.ImpactPoint; Plan.BackHeight = FMath::Abs(Plan.BackLedge.Z - Plan.BackFloor.Z); }
            }
        }
        else Plan.Depth = FMath::Max(0.f, FVector::Dist2D(Plan.FrontLedge,RoomHit.ImpactPoint));
    }
    // A mantle also requires capsule room on the near side of the top, even without a far edge.
    const FVector MantleRoom = Plan.FrontLedge + Forward * (Radius + Definition->Clearance) + FVector(0,0,HalfHeight + Definition->Clearance);
    if (GetWorld()->OverlapBlockingTestByChannel(MantleRoom, FQuat::Identity, Capsule->GetCollisionObjectType(), Shape, Query)) return Refuse(TEXT("top-room"));
    if (!SelectMontage(Plan)) return Refuse(TEXT("selection"));
    return true;
}

bool UPDTraversalComponent::TryTraversalOrConsumeJump()
{
    bJumpHeld = true;
    if (LocalState.bActive || RunningAbility.IsValid() || PendingFallbackSequence > 0) { bJumpConsumed = true; return true; }
    BindAbilitySystem();
    if (!Body.IsValid() || !Body->IsLocallyControlled() || !BoundASC.IsValid() || !AbilityHandle.IsValid()) return false;
    PendingDirection = Body->GetActorForwardVector().GetSafeNormal2D();
    FPDTraversalState Candidate;
    if (!BuildPlan(PendingDirection, Candidate))
    { UE_LOG(LogPDTraversal, Verbose, TEXT("No candidate mode=%d montage=%s"), int32(Body->GetCharacterMovement()->MovementMode), *GetNameSafe(Candidate.Montage)); bJumpConsumed = false; return false; }
    if (++NextSequence <= 0) NextSequence = 1;
    Candidate.Sequence = NextSequence; PendingPlan = Candidate; bJumpConsumed = true;
    bPendingStartedOnGround = Body->GetCharacterMovement()->IsMovingOnGround();
    if (!BoundASC->TryActivateAbility(AbilityHandle))
    { UE_LOG(LogPDTraversal, Verbose, TEXT("Activation refused seq=%d"), Candidate.Sequence); bJumpConsumed = false; PendingPlan = {}; return false; }
    return bJumpConsumed;
}
void UPDTraversalComponent::ReleaseJump() { bJumpHeld = false; bJumpConsumed = false; }

bool UPDTraversalComponent::BeginAbility(UPDGA_Traversal* Ability, const FPDTraversalState& Plan, bool bAuthority)
{
    if (!Ability || !Body.IsValid() || !Body->IsAlive() || Plan.Sequence <= 0 || !Plan.Montage || LocalState.bActive) return false;
    if (bAuthority && Plan.Sequence <= ReplicatedState.Sequence)
    { UE_LOG(LogPDTraversal, Verbose, TEXT("Stale request seq=%d last=%d"), Plan.Sequence, ReplicatedState.Sequence); return false; }
    // The owner's prediction and the server both recheck the standing capsule before
    // committing posture. Planning/selection failure leaves crouch completely unchanged.
    if (!CanStandForTraversal()) return false;
    if (bAuthority && GetWorld()->GetTimeSeconds() - LastRequestAt < 0.12f) return false;
    FPDTraversalState CheckedPlan = Plan;
    if (!SetWarpTargets(CheckedPlan))
    { UE_LOG(LogPDTraversal, Verbose, TEXT("Warp validation refused seq=%d montage=%s"), Plan.Sequence, *GetNameSafe(Plan.Montage)); CleanupLocalState(false); return false; }
    const bool bStartedCrouched = Body->bIsCrouched;
    if (bStartedCrouched)
    {
        // UnCrouch performs CMC's final encroachment check and mesh adjustment, without
        // clearing bWantsToCrouch until montage startup succeeds. Failed attempts
        // preserve the toggle; a successful action finishes standing by default.
        Body->GetCharacterMovement()->UnCrouch();
        // Capsule expansion can synchronously trigger overlaps that kill/destroy the
        // character or cancel this ability before traversal has taken ownership.
        if (!Body.IsValid() || !Body->IsAlive() || Body->IsActorBeingDestroyed()
            || !IsValid(Ability) || !Ability->IsActive())
        { CleanupLocalState(false); return false; }
        if (Body->bIsCrouched) { CleanupLocalState(false); return false; }
    }
    if (bAuthority)
    {
        LastRequestAt = GetWorld()->GetTimeSeconds();
        CheckedPlan.ServerStartTime = ServerTime();
        ReplicatedState = CheckedPlan; ReplicatedState.bActive = true;
    }
    RunningAbility = Ability;
    CheckedPlan.bActive = true; ApplyLocalState(CheckedPlan);
    UAbilitySystemComponent* ASC = BoundASC.Get();
    if (!ASC || ASC->PlayMontage(Ability, Ability->GetCurrentActivationInfo(), CheckedPlan.Montage,
        CheckedPlan.PlayRate, NAME_None, CheckedPlan.StartTime) <= 0.f)
    {
        EndAbility(Ability, true);
        // If montage startup itself fails, honor the current input immediately. Never
        // restore a cached intent that might overwrite a crouch release.
        UCharacterMovementComponent* Movement = Body->GetCharacterMovement();
        if (bStartedCrouched && Movement->bWantsToCrouch && Movement->CanCrouchInCurrentState()) Movement->Crouch();
        return false;
    }
    BindMontageBlendingOut(Body->GetMesh()->GetAnimInstance());
    Body->UnCrouch();
    if (bAuthority) Body->ForceNetUpdate();
    UE_LOG(LogPDTraversal, Log, TEXT("Start %s seq=%d authority=%d action=%d montage=%s height=%.1f depth=%.1f"),
        *GetOwner()->GetName(), Plan.Sequence, bAuthority, int32(Plan.Action), *Plan.Montage->GetName(), Plan.Height, Plan.Depth);
    return true;
}

void UPDTraversalComponent::ApplyLocalState(const FPDTraversalState& State)
{
    APDCharacterBase* Character = Body.Get(); if (!Character || !Character->IsAlive()) return;
    if (LocalState.bActive && LocalState.Sequence != State.Sequence) CleanupLocalState(true);
    if (!LocalState.bActive)
    {
        PreviousMovementMode = Character->GetCharacterMovement()->MovementMode;
        bPreviousOrientRotation = Character->GetCharacterMovement()->bOrientRotationToMovement;
        bPreviousControllerRotation = Character->GetCharacterMovement()->bUseControllerDesiredRotation;
        ExecutionStartedAt = GetWorld()->GetTimeSeconds();
        Character->InterruptHandActions();
        if (BoundASC.IsValid()) { BoundASC->AddLooseGameplayTag(TAG_PD_State_HandsBlocked); bHandsBlockedByUs = true; }
        if (GetNetMode() == NM_DedicatedServer)
        {
            SavedMeshTickOption = uint8(Character->GetMesh()->VisibilityBasedAnimTickOption);
            Character->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            bChangedMeshTick = true;
        }
        if (Character->HasAuthority() || Character->IsLocallyControlled()) Character->StopJumping();
    }
    // Server selection can replace a predicted obstacle without changing the request sequence.
    // Restore precisely the component we changed, independently of the replicated snapshot.
    if (bIgnoredObstacleByUs && IgnoredObstacle.Get() != State.Obstacle)
    {
        if (IgnoredObstacle.IsValid()) Character->GetCapsuleComponent()->IgnoreComponentWhenMoving(IgnoredObstacle.Get(), false);
        IgnoredObstacle.Reset(); bIgnoredObstacleByUs = false;
    }
    if (State.Obstacle && !Character->GetCapsuleComponent()->GetMoveIgnoreComponents().Contains(State.Obstacle))
    {
        Character->GetCapsuleComponent()->IgnoreComponentWhenMoving(State.Obstacle, true);
        IgnoredObstacle = State.Obstacle; bIgnoredObstacleByUs = true;
    }
    if (Character->HasAuthority() || Character->IsLocallyControlled()) Character->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
    LocalState = State;
    SetComponentTickInterval(0.f);
}

void UPDTraversalComponent::BindMontageBlendingOut(UAnimInstance* Anim)
{
    if (TraversalAnim.IsValid())
        if (FAnimMontageInstance* Instance = TraversalAnim->GetMontageInstanceForID(TraversalMontageInstanceId))
            if (Instance->OnMontageBlendingOutStarted.IsBoundToObject(this)) Instance->OnMontageBlendingOutStarted.Unbind();
    TraversalMontageInstanceId = INDEX_NONE;
    TraversalAnim = Anim;
    if (Anim && LocalState.bActive)
        if (FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(LocalState.Montage))
        {
            TraversalMontageInstanceId = Instance->GetInstanceID();
            FOnMontageBlendingOutStarted Delegate;
            Delegate.BindUObject(this, &ThisClass::OnMontageBlendingOut, TraversalMontageInstanceId, LocalState.Sequence);
            Anim->Montage_SetBlendingOutDelegate(Delegate, LocalState.Montage);
        }
}

void UPDTraversalComponent::OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, int32 InstanceId, int32 Sequence)
{
    // Root-motion replication can replace a playing instance of the same asset.
    // A queued blend-out from that old instance must not terminate its replacement.
    if (!LocalState.bActive || LocalState.Montage != Montage
        || LocalState.Sequence != Sequence || TraversalMontageInstanceId != InstanceId) return;
    if (TraversalAnim.IsValid())
        if (const FAnimMontageInstance* Current = TraversalAnim->GetActiveInstanceForMontage(Montage);
            Current && Current->GetInstanceID() != InstanceId)
        {
            BindMontageBlendingOut(TraversalAnim.Get());
            return;
        }
    // CMC root-motion replication may stop/replace the observer's local instance
    // before the durable traversal state arrives. Only the server ends that action.
    if (GetOwner()->GetLocalRole() == ROLE_SimulatedProxy && ReplicatedState.bActive) return;
    // GASP hands movement back on OnBlendOut, including authored input/force blend-outs.
    // Montage_Stop reports those as interrupted too. Explicit cancellation unbinds us first.
    if (RunningAbility.IsValid()) RunningAbility->FinishTraversal(false);
    else CleanupLocalState(false, true);
}

void UPDTraversalComponent::CleanupLocalState(bool bStopMontage, bool bCompleted)
{
    if (LocalState.bActive)
        UE_LOG(LogPDTraversal, Verbose, TEXT("Cleanup %s seq=%d completed=%d stop=%d role=%d replicated_active=%d"),
            *GetOwner()->GetName(), LocalState.Sequence, bCompleted, bStopMontage, int32(GetOwner()->GetLocalRole()), ReplicatedState.bActive);
    if (bCompleted) LastLocallyCompletedSequence = FMath::Max(LastLocallyCompletedSequence, LocalState.Sequence);
    BindMontageBlendingOut(nullptr);
    APDCharacterBase* Character = Body.Get();
    if (Character)
    {
        if (bStopMontage && LocalState.Montage)
            if (UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance()) Anim->Montage_Stop(0.12f, LocalState.Montage);
        if (bIgnoredObstacleByUs && IgnoredObstacle.IsValid()) Character->GetCapsuleComponent()->IgnoreComponentWhenMoving(IgnoredObstacle.Get(), false);
        if (bChangedMeshTick) Character->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption(SavedMeshTickOption);
        UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
        // Health and knockback can already have taken ownership of the movement mode.
        if (LocalState.bActive && Character->IsAlive() && Movement->MovementMode == MOVE_Flying
            && (Character->HasAuthority() || Character->IsLocallyControlled()))
        {
            Movement->bOrientRotationToMovement = bPreviousOrientRotation;
            Movement->bUseControllerDesiredRotation = bPreviousControllerRotation;
            // Original AC_TraversalLogic: Hurdle/Mantle (including Climb) finish on
            // the floor; Vault leaves the obstacle in the air. CMC restores the
            // walking floor/base without manufacturing a falling/landing event.
            const bool bGroundedExit = bCompleted
                && (LocalState.Action == EPDTraversalAction::Hurdle || LocalState.Action == EPDTraversalAction::Mantle);
            Movement->SetMovementMode(bGroundedExit ? MOVE_Walking : MOVE_Falling);
        }
        // Death can stop CMC before a root-motion-blocked replicated location is applied.
        // After stopping our montage, let the native path consume that cached server state.
        if (bStopMontage && (LocalState.Sequence > 0 || ReplicatedState.Sequence > 0)
            && Character->GetLocalRole() == ROLE_SimulatedProxy
            && !Character->IsAlive() && !Movement->IsComponentTickEnabled())
            Character->OnRep_ReplicatedMovement();
    }
    if (bHandsBlockedByUs && BoundASC.IsValid()) BoundASC->RemoveLooseGameplayTag(TAG_PD_State_HandsBlocked);
    if (Warping.IsValid())
        for (const FName Name : {FName(TEXT("FrontLedge")), FName(TEXT("BackLedge")), FName(TEXT("BackFloor"))}) Warping->RemoveWarpTarget(Name);
    bHandsBlockedByUs = bIgnoredObstacleByUs = bChangedMeshTick = false;
    IgnoredObstacle.Reset();
    LocalState = {}; RunningAbility.Reset(); SetComponentTickInterval(0.05f);
}

void UPDTraversalComponent::EndAbility(UPDGA_Traversal* Ability, bool bCancelled)
{
    if (RunningAbility.IsValid() && RunningAbility.Get() != Ability) return;
    const int32 Sequence = LocalState.bActive ? LocalState.Sequence : PendingPlan.Sequence;
    const bool bUnconfirmedPrediction = bCancelled && GetOwner()->GetLocalRole() == ROLE_AutonomousProxy
        && ReplicatedState.Sequence != Sequence;
    if (GetOwner()->HasAuthority() && ReplicatedState.bActive)
    { ReplicatedState.bActive = false; ReplicatedState.bCompleted = !bCancelled; if (Body.IsValid()) Body->ForceNetUpdate(); }
    CleanupLocalState(bCancelled, !bCancelled);
    if (bUnconfirmedPrediction) FallbackJump(Sequence);
    UE_LOG(LogPDTraversal, Log, TEXT("End %s seq=%d cancelled=%d"), *GetOwner()->GetName(), Sequence, bCancelled);
}
void UPDTraversalComponent::CancelTraversal()
{
    if (RunningAbility.IsValid() && RunningAbility->IsActive()) RunningAbility->FinishTraversal(true);
    else CleanupLocalState(true);
}
void UPDTraversalComponent::RejectRequest(int32 Sequence)
{
    if (GetOwner()->HasAuthority()) ClientRejectRequest(Sequence);
    else FallbackJump(Sequence);
}
void UPDTraversalComponent::ClientRejectRequest_Implementation(int32 Sequence)
{
    if (PendingPlan.Sequence != Sequence) return;
    CancelTraversal(); FallbackJump(Sequence);
}
void UPDTraversalComponent::FallbackJump(int32 Sequence)
{
    if (Sequence <= 0 || Sequence != PendingPlan.Sequence || Sequence == LastRejectedSequence) return;
    LastRejectedSequence = Sequence;
    if (!Body.IsValid() || !Body->IsLocallyControlled() || !Body->IsAlive() || Body->IsActorBeingDestroyed()) return;
    bJumpConsumed = false;
    PendingFallbackSequence = Sequence;
    FallbackDeadline = GetWorld()->GetTimeSeconds() + (Definition ? Definition->RequestTimeout : 0.f);
    SetComponentTickInterval(0.f);
    TryDeferredFallbackJump();
}
void UPDTraversalComponent::TryDeferredFallbackJump()
{
    if (PendingFallbackSequence <= 0 || LocalState.bActive) return;
    if (!Body.IsValid() || !Body->IsLocallyControlled() || !Body->IsAlive() || Body->IsActorBeingDestroyed())
    { PendingFallbackSequence = 0; return; }
    // A rejected predicted montage may have lifted the capsule before CMC's correction arrives.
    // Preserve a ground press until jumping is legal again; do not invent an air jump.
    if (!Body->CanJump() && bPendingStartedOnGround && GetWorld()->GetTimeSeconds() < FallbackDeadline) return;
    PendingFallbackSequence = 0;
    SetComponentTickInterval(0.05f);
    if (!Body->CanJump()) return;
    Body->Jump();
    // A released press still produces one ordinary jump, without leaving bPressedJump latched.
    if (!bJumpHeld)
    {
        TWeakObjectPtr<APDCharacterBase> WeakBody = Body;
        GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateLambda([WeakBody]()
        { if (WeakBody.IsValid()) WeakBody->StopJumping(); }));
    }
}

void UPDTraversalComponent::OnRep_State()
{
    if (!ReplicatedState.bActive)
    {
        if (LocalState.bActive && LocalState.Sequence <= ReplicatedState.Sequence)
        {
            // Actor state and GAS RPCs use different channels. Retain the server's
            // normal/cancelled exit even when its state arrives before the GAS end.
            UPDGA_Traversal* Ability = RunningAbility.Get();
            CleanupLocalState(true, ReplicatedState.bCompleted);
            if (Ability) Ability->FinishTraversal(!ReplicatedState.bCompleted);
        }
        return;
    }
    if (!Body.IsValid() || !Body->IsAlive() || !Definition || ReplicatedState.Sequence < LocalState.Sequence) return;
    if (PendingFallbackSequence == ReplicatedState.Sequence) PendingFallbackSequence = 0;
    const bool bSameMontage = LocalState.bActive && LocalState.Sequence == ReplicatedState.Sequence && LocalState.Montage == ReplicatedState.Montage;
    FPDTraversalState State = ReplicatedState;
    if (!SetWarpTargets(State)) return;
    ApplyLocalState(State);
    UAnimInstance* Anim = Body->GetMesh()->GetAnimInstance();
    const float Position = State.StartTime + FMath::Max(0.f, ServerTime() - State.ServerStartTime) * State.PlayRate * State.Montage->RateScale;
    if (!Anim || Position >= State.Montage->GetPlayLength()) return;
    if (!bSameMontage || !Anim->Montage_IsPlaying(State.Montage))
    {
        if (Body->IsLocallyControlled() && BoundASC.IsValid() && RunningAbility.IsValid())
            BoundASC->PlayMontage(RunningAbility.Get(), RunningAbility->GetCurrentActivationInfo(), State.Montage, State.PlayRate, NAME_None, Position);
        else Anim->Montage_Play(State.Montage, State.PlayRate, EMontagePlayReturnType::MontageLength, Position, true);
    }
    else if (FMath::Abs(Anim->Montage_GetPosition(State.Montage) - Position) > 0.2f)
        Anim->Montage_SetPosition(State.Montage, Position);
    BindMontageBlendingOut(Anim);
}
float UPDTraversalComponent::ServerTime() const
{
    const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
    return GS ? GS->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}
void UPDTraversalComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction* Function)
{
    Super::TickComponent(Delta, Type, Function);
    BindAbilitySystem();
    TryDeferredFallbackJump();
    // Referenced montage/obstacle objects and the PlayerState ASC can become ready
    // after the initial state notification. Retry an unapplied authoritative action
    // on observers, but never replay an instance that already finished locally.
    if (GetOwner()->GetLocalRole() == ROLE_SimulatedProxy && ReplicatedState.bActive
        && !LocalState.bActive && ReplicatedState.Sequence > LastLocallyCompletedSequence)
        OnRep_State();
    if (!LocalState.bActive || !Body.IsValid()) return;
    UAnimInstance* Anim = Body->GetMesh()->GetAnimInstance();
    const EMovementMode Mode = Body->GetCharacterMovement()->MovementMode;
    const bool bInvalidMode = Mode != MOVE_Flying && (Body->HasAuthority()
        || (Body->IsLocallyControlled() && Mode != MOVE_Walking && Mode != MOVE_Falling));
    const bool bInvalid = !Body->IsAlive() || !LocalState.Obstacle || LocalState.Obstacle->Mobility != EComponentMobility::Static
        || !Anim || !Definition || GetWorld()->GetTimeSeconds() - ExecutionStartedAt > Definition->MaxDuration + Definition->RequestTimeout
        || bInvalidMode;
    if (bInvalid) { CancelTraversal(); return; }
    // A pre-activation CMC correction can still be in flight when predicted traversal begins.
    // The server's durable execution state decides acceptance and termination.
    if (Body->IsLocallyControlled() && !Body->HasAuthority() && Mode != MOVE_Flying)
        Body->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
    if (!Anim->Montage_IsPlaying(LocalState.Montage))
    {
        if (GetOwner()->GetLocalRole() == ROLE_SimulatedProxy && ReplicatedState.bActive)
            return;
        else if (RunningAbility.IsValid()) RunningAbility->FinishTraversal(false);
        else CleanupLocalState(false, true);
    }
    else if (const FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(LocalState.Montage);
        Instance && Instance->GetInstanceID() != TraversalMontageInstanceId)
        BindMontageBlendingOut(Anim);
}
void UPDTraversalComponent::OnLifeStateChanged(EPDLifeState, EPDLifeState NewState)
{ if (NewState != EPDLifeState::Alive) { PendingFallbackSequence = 0; bJumpHeld = bJumpConsumed = false; CancelTraversal(); } }
void UPDTraversalComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    PendingFallbackSequence = 0; bJumpHeld = bJumpConsumed = false; CancelTraversal();
    if (Body.IsValid() && Body->GetHealthComponent()) Body->GetHealthComponent()->OnLifeStateChanged.RemoveDynamic(this, &ThisClass::OnLifeStateChanged);
    if (BoundASC.IsValid() && GetOwner()->HasAuthority() && AbilityHandle.IsValid()) BoundASC->ClearAbility(AbilityHandle);
    Super::EndPlay(Reason);
}
void UPDTraversalComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{ Super::GetLifetimeReplicatedProps(OutLifetimeProps); DOREPLIFETIME(UPDTraversalComponent, ReplicatedState); }
