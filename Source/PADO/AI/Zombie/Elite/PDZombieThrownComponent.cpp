#include "PDZombieThrownComponent.h"

#include "PDZombieElite.h"
#include "AI/Zombie/PDZombie.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationAsset.h"
#include "Animation/PoseSnapshot.h"
#include "Animation/Skeleton.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Navigation/CrowdFollowingComponent.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"
#include "AI/Zombie/PDZombieController.h"
#include "AI/Zombie/Animation/PDZombieAnimInstance.h"

namespace PDThrownZombie
{
    const FName PelvisBone(TEXT("pelvis"));
    const FName RagdollProfile(TEXT("Ragdoll"));
    /** Fallback when no elite carrier is known (no get-up clip): the old fixed recovery time. */
    constexpr float FallbackRecoverySeconds = 1.2f;
    constexpr float FallbackSettleSeconds = 0.55f;
    constexpr float FallbackGetUpBlendSeconds = 0.6f;
    constexpr float FallbackPullSeconds = 0.5f;
    constexpr float FallbackResumeLeadSeconds = 0.3f;
    constexpr float FallbackLyingWaistHeight = 26.0f;
    /** A called-over zombie that never got picked up goes back to its AI after this long (the elite gives up sooner). */
    constexpr float SummonTimeoutSeconds = 8.0f;
    constexpr float FallbackMaxSpinDegreesPerSecond = 650.0f;
    constexpr float FallbackSlideScale = 0.3f;
    constexpr float FallbackSlideDeceleration = 1000.0f;
    constexpr float FallbackStruggleSpeed = 160.0f;
    constexpr float FallbackStruggleInterval = 0.35f;
    /** Flip timing when no flight time was predicted (dropped by a carrier that died). */
    constexpr float DefaultFlightSeconds = 0.8f;
    /** Slower landings just stop. */
    constexpr float MinSlideSpeed = 30.0f;
    constexpr float SlideStopSpeed = 5.0f;
    /** A carrier that is not an elite sends no hold confirmations (KeepHeldBy): the zombie lets go after this long. */
    constexpr float FallbackMaxHeldSeconds = 5.0f;
    /** Longest frame step counted toward the hold confirmation timeout (a hitch is not a carrier that stopped holding). */
    constexpr float MaxHeartbeatStep = 0.1f;
    /** Still off the ground this long after the throw: it keeps flying only while it is actually falling... */
    constexpr float MaxFlightSeconds = 5.0f;
    /** ...slower than this it is caught on something it cannot stand on, and goes back to its AI where it is. */
    constexpr float StuckFallSpeed = 10.0f;
    /** StartFall looks this far down for the floor it will land on (flip timing). */
    constexpr float FallFloorSearchDepth = 5000.0f;
    const FName HandBones[] = { TEXT("hand_l"), TEXT("hand_r") };
    const FName FootBones[] = { TEXT("foot_l"), TEXT("foot_r") };

    /** Pelvis of the clip's first frame in component space, read from the animation data. */
    bool GetClipPelvisTransform(const UAnimSequence& Sequence, FTransform& OutPelvis)
    {
        const USkeleton* Skeleton = Sequence.GetSkeleton();
        if (!Skeleton) return false;
        const FReferenceSkeleton& Reference = Skeleton->GetReferenceSkeleton();
        int32 Bone = Reference.FindBoneIndex(PelvisBone);
        if (Bone == INDEX_NONE) return false;
        const FAnimExtractContext Context(0.0);
        OutPelvis = FTransform::Identity;
        for (; Bone != INDEX_NONE; Bone = Reference.GetParentIndex(Bone))
        {
            FTransform Local;
            Sequence.GetBoneTransform(Local, FSkeletonPoseBoneIndex(Bone), Context, false);
            OutPelvis = OutPelvis * Local;
        }
        return true;
    }
}

float UPDZombieThrownComponent::ComputeFlightSeconds(const float StartZ, const float VelocityZ, const float LandZ, const float Gravity)
{
    if (Gravity <= UE_KINDA_SMALL_NUMBER) return 0.0f;
    // StartZ + Vz t - g t^2 / 2 = LandZ: the later root is the landing.
    const float Discriminant = VelocityZ * VelocityZ + 2.0f * Gravity * (StartZ - LandZ);
    if (Discriminant < 0.0f) return 0.0f;
    return FMath::Max(0.0f, (VelocityZ + FMath::Sqrt(Discriminant)) / Gravity);
}

float UPDZombieThrownComponent::ComputeFlightSpin(const float Seconds, const float FlightSeconds, const float MaxSpinRadiansPerSecond)
{
    if (Seconds <= 0.0f) return 0.0f;
    const float Rate = FMath::Min(UE_TWO_PI / FMath::Max(FlightSeconds, UE_KINDA_SMALL_NUMBER),
        FMath::Max(MaxSpinRadiansPerSecond, UE_KINDA_SMALL_NUMBER));
    return FMath::Min(UE_TWO_PI, Rate * Seconds);
}

UPDZombieThrownComponent::UPDZombieThrownComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    // Move the mesh (and its kinematic pelvis) before physics runs. Moving it during physics left the simulated limbs
    // one step behind the pelvis, so fast motion (pulled into the hand, ~15 m/s flight) drew the joints pulled apart.
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
    SetIsReplicatedByDefault(true);
}

void UPDZombieThrownComponent::OrderTicks(APDZombie& Zombie, const bool bEnable)
{
    USkeletalMeshComponent* Mesh = Zombie.GetMesh();
    if (bEnable)
    {
        if (!bTickOrdered && Mesh) Mesh->AddTickPrerequisiteComponent(this);
        bTickOrdered = true;
        // The replicated carrier can arrive after the phase on clients; add it whenever it becomes known.
        if (!OrderedCarrierMesh.IsValid() && IsValid(Carrier) && Carrier->GetMesh())
        {
            OrderedCarrierMesh = Carrier->GetMesh();
            AddTickPrerequisiteComponent(Carrier->GetMesh());
        }
    }
    else if (!bEnable && bTickOrdered)
    {
        if (Mesh) Mesh->RemoveTickPrerequisiteComponent(this);
        if (OrderedCarrierMesh.IsValid()) RemoveTickPrerequisiteComponent(OrderedCarrierMesh.Get());
        OrderedCarrierMesh.Reset();
        bTickOrdered = false;
    }
}

void UPDZombieThrownComponent::RestoreMeshTicks(APDZombie& Zombie)
{
    // A dead zombie's own death ragdoll orders its meshes (post physics behind its body); leave those alone.
    if (!Zombie.IsAlive()) return;
    TInlineComponentArray<USkeletalMeshComponent*> Meshes(&Zombie);
    if (!bMeshTickGroupsSaved)
    {
        for (USkeletalMeshComponent* Mesh : Meshes) SavedMeshTickGroups.Emplace(Mesh, Mesh->PrimaryComponentTick.TickGroup);
        bMeshTickGroupsSaved = true;
    }
    for (USkeletalMeshComponent* Mesh : Meshes)
    {
        // The intended order is pre physics (see the constructor): the mesh moves with its kinematic pelvis before
        // physics runs, so the simulated limbs keep up.
        const auto* Saved = SavedMeshTickGroups.FindByPredicate([Mesh](const auto& Entry) { return Entry.Key.Get() == Mesh; });
        if (Saved && Mesh->PrimaryComponentTick.TickGroup.GetValue() != Saved->Value.GetValue()) Mesh->SetTickGroup(Saved->Value.GetValue());
        // Collected first: removing edits the list being read.
        TArray<UActorComponent*, TInlineAllocator<4>> Foreign;
        for (const FTickPrerequisite& Prerequisite : Mesh->PrimaryComponentTick.GetPrerequisites())
        {
            auto* Other = Cast<USkeletalMeshComponent>(Prerequisite.PrerequisiteObject.Get());
            if (Other && Other->GetOwner() != &Zombie) Foreign.Add(Other);
        }
        for (UActorComponent* Other : Foreign) Mesh->RemoveTickPrerequisiteComponent(Other);
    }
}

APDZombie* UPDZombieThrownComponent::Body() const { return Cast<APDZombie>(GetOwner()); }

void UPDZombieThrownComponent::PauseAI(APDZombie& Zombie)
{
    if (bPausedBrain || bMovementSaved) return;
    // End the attack first: an attack turns "orient to movement" off and only gives it back when it ends. Saved during
    // an attack, the zombie came back from the throw walking with its body fixed (sideways or backwards: a moonwalk).
    Zombie.CancelAttack();
    Zombie.CancelTurn();
    SavedMovementMode = Zombie.GetCharacterMovement()->MovementMode;
    bSavedOrientToMovement = Zombie.GetCharacterMovement()->bOrientRotationToMovement;
    bMovementSaved = true;
    if (AAIController* AI = Cast<AAIController>(Zombie.GetController()))
    {
        AI->StopMovement();
        if (UBrainComponent* Brain = AI->GetBrainComponent(); Brain && Brain->IsRunning())
        {
            Brain->PauseLogic(TEXT("Elite zombie carry"));
            bPausedBrain = true;
        }
    }
}

bool UPDZombieThrownComponent::Summon(APDZombie& InCarrier, AActor* InChaseTarget, const bool bComeOver)
{
    APDZombie* Zombie = Body();
    if (!Zombie || !Zombie->HasAuthority() || !Zombie->IsAlive() || IsReserved() || &InCarrier == Zombie) return false;
    Carrier = &InCarrier;
    ChaseTarget = InChaseTarget;
    if (bComeOver)
    {
        PauseAI(*Zombie);
        // Walk to the elite (path following still runs while the StateTree is paused).
        if (AAIController* AI = Cast<AAIController>(Zombie->GetController())) AI->MoveToActor(&InCarrier, 120.0f, true, true, false);
    }
    SetPhase(EPDZombieThrownPhase::Summoned);
    return true;
}

bool UPDZombieThrownComponent::Reserve(APDZombie& InCarrier, AActor* InChaseTarget)
{
    APDZombie* Zombie = Body();
    const bool bCalledBySame = Phase == EPDZombieThrownPhase::Summoned && Carrier == &InCarrier;
    if (!Zombie || !Zombie->HasAuthority() || !Zombie->IsAlive() || (IsReserved() && !bCalledBySame) || &InCarrier == Zombie) return false;
    Carrier = &InCarrier;
    if (InChaseTarget) ChaseTarget = InChaseTarget;
    Zombie->GetCapsuleComponent()->OnComponentHit.AddUniqueDynamic(this, &ThisClass::HandleHit);
    PauseAI(*Zombie);
    if (AAIController* AI = Cast<AAIController>(Zombie->GetController()))
    {
        AI->StopMovement();
        // Off the crowd while in hand: its agent sat on top of the carrier and crowd avoidance held the carrier to a
        // crawl (about a third of its speed) when it walked with the zombie to a throwing spot.
        if (auto* Crowd = Cast<UCrowdFollowingComponent>(AI->GetPathFollowingComponent()); Crowd && !bCrowdStateSaved)
        {
            SavedCrowdState = static_cast<uint8>(Crowd->GetCrowdSimulationState());
            bCrowdStateSaved = true;
            Crowd->SetCrowdSimulationState(ECrowdSimulationState::Disabled);
        }
    }
    Zombie->GetCharacterMovement()->StopMovementImmediately();
    Zombie->GetCharacterMovement()->DisableMovement();
    Zombie->GetCharacterMovement()->bOrientRotationToMovement = false;
    Zombie->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SecondsSinceHeldHeartbeat = 0.0f;
    SetPhase(EPDZombieThrownPhase::Preparing);
    return true;
}

bool UPDZombieThrownComponent::Hold()
{
    APDZombie* Zombie = Body();
    if (!Zombie || !Zombie->HasAuthority() || Phase != EPDZombieThrownPhase::Preparing ||
        !IsValid(Carrier) || !Carrier->IsAlive() || !Zombie->IsAlive()) return false;
    Zombie->AttachToComponent(Carrier->GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, TEXT("hand_r"));
    // The carrier walks with it (carry to a throwing spot): its capsule kept running into the dangling limb bodies and
    // crawled at a quarter of its speed. Release() clears this.
    Carrier->GetCapsuleComponent()->IgnoreActorWhenMoving(Zombie, true);
    // Capsule follows the hand. The mesh lies across it with its waist near the palm.
    Zombie->SetActorRelativeLocation(FVector::ZeroVector);
    SecondsSinceHeldHeartbeat = 0.0f;
    SetPhase(EPDZombieThrownPhase::Held);
    return true;
}

void UPDZombieThrownComponent::KeepHeldBy(const APDZombie& By)
{
    if (Carrier.Get() == &By) SecondsSinceHeldHeartbeat = 0.0f;
}

bool UPDZombieThrownComponent::Launch(const FVector& Velocity, float Damage, float Penetration, AActor* InChaseTarget, float LandingDamage)
{
    APDZombie* Zombie = Body();
    if (!Zombie || !Zombie->HasAuthority() || Phase != EPDZombieThrownPhase::Held || !Zombie->IsAlive()) return false;
    ChaseTarget = InChaseTarget;
    Zombie->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
    Zombie->SetActorRotation(FRotator(0.0f, Velocity.Rotation().Yaw, 0.0f));
    Zombie->GetCapsuleComponent()->IgnoreActorWhenMoving(Carrier, true);
    if (IsValid(Carrier)) Carrier->GetCapsuleComponent()->IgnoreActorWhenMoving(Zombie, true);
    Zombie->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    ImpactDamage = Damage;
    ImpactPenetration = Penetration;
    LandingSelfDamage = FMath::Max(0.0f, LandingDamage);
    bHitApplied = false;
    PreviousLocation = Zombie->GetActorLocation();
    // Time the flip to land face down: the arc comes down where the target stands (capsule on its floor).
    const float StartZ = Zombie->GetActorLocation().Z;
    const float LandZ = InChaseTarget ? InChaseTarget->GetActorLocation().Z - InChaseTarget->GetSimpleCollisionHalfHeight() +
        Zombie->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : StartZ;
    ExpectedFlightSeconds = ComputeFlightSeconds(StartZ, Velocity.Z, LandZ, FMath::Abs(Zombie->GetCharacterMovement()->GetGravityZ()));
    Zombie->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    Zombie->LaunchCharacter(Velocity, true, true);
    SetPhase(EPDZombieThrownPhase::Flying);
    return true;
}

bool UPDZombieThrownComponent::StartFall(UAnimSequence* GetUpAnimation, const float GetUpPlayRate, UAnimSequence* FlightAnimation,
    AActor* InChaseTarget)
{
    APDZombie* Zombie = Body();
    if (!Zombie || !Zombie->HasAuthority() || !Zombie->IsAlive() || IsReserved()) return false;
    Carrier = nullptr;
    ChaseTarget = InChaseTarget;
    FallGetUpAnimation = GetUpAnimation;
    FallFlightAnimation = FlightAnimation;
    FallGetUpPlayRate = FMath::Max(0.1f, GetUpPlayRate);
    // A drop from a ceiling lands well past the safe landing speed: no fall damage until it is back to its AI.
    bSavedFallDamage = Zombie->IsFallDamageEnabled();
    bFallDamageSuppressed = true;
    Zombie->SetFallDamageEnabled(false);
    PauseAI(*Zombie);
    Zombie->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
    Zombie->GetCharacterMovement()->bOrientRotationToMovement = false;
    Zombie->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    // Nothing hurts a player it falls on, or the zombie itself.
    ImpactDamage = 0.0f;
    ImpactPenetration = 0.0f;
    LandingSelfDamage = 0.0f;
    bHitApplied = false;
    // Time the flip to the fall down to the floor below (players are not the floor). None found: the default flip time.
    const FVector Start = Zombie->GetActorLocation();
    FCollisionObjectQueryParams Floors;
    Floors.AddObjectTypesToQuery(ECC_WorldStatic);
    Floors.AddObjectTypesToQuery(ECC_WorldDynamic);
    FHitResult Floor;
    const float HalfHeight = Zombie->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    ExpectedFlightSeconds = GetWorld()->LineTraceSingleByObjectType(Floor, Start, Start - FVector(0.0f, 0.0f, PDThrownZombie::FallFloorSearchDepth),
        Floors, FCollisionQueryParams(SCENE_QUERY_STAT(PDZombieFall), false, Zombie))
        ? ComputeFlightSeconds(Start.Z, Zombie->GetVelocity().Z, Floor.ImpactPoint.Z + HalfHeight, FMath::Abs(Zombie->GetCharacterMovement()->GetGravityZ()))
        : 0.0f;
    Zombie->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    PreviousLocation = Start;
    SetPhase(EPDZombieThrownPhase::Flying);
    return true;
}

void UPDZombieThrownComponent::SetPhase(EPDZombieThrownPhase NewPhase)
{
    Phase = NewPhase;
    StateSeconds = 0.0f;
    OnRep_Phase();
    GetOwner()->ForceNetUpdate();
}

void UPDZombieThrownComponent::OnRep_Phase()
{
    StateSeconds = 0.0f;
    APDZombie* Zombie = Body();
    if (!Zombie) return;
    const bool bCarryPhase = Phase == EPDZombieThrownPhase::Summoned || Phase == EPDZombieThrownPhase::Preparing ||
        Phase == EPDZombieThrownPhase::Held;
    // A client misses Free when the zombie is taken again before Free replicates (picked up right after it got up):
    // finish the last throw first. Its get-up state otherwise carried into this pickup (the pose update stayed in the
    // get-up branch, and the pull-in started from where the last pickup had been).
    if (bCarryPhase && (LastSeenPhase == EPDZombieThrownPhase::Flying || LastSeenPhase == EPDZombieThrownPhase::Recovering))
        ReturnToFree(*Zombie);
    LastSeenPhase = Phase;
    // Every phase change: a carrier's death ragdoll may have moved the meshes behind its corpse while this zombie was in
    // its hand; taken again, the meshes get the pre-physics order back.
    RestoreMeshTicks(*Zombie);
    if (Phase == EPDZombieThrownPhase::Recovering)
    {
        LandingRotation = Zombie->GetMesh()->GetRelativeRotation().Quaternion();
        bGettingUp = false;
    }
    if (!bSavedPose && Phase != EPDZombieThrownPhase::Free)
    {
        SavedMeshLocation = Zombie->GetMesh()->GetRelativeLocation();
        SavedMeshRotation = Zombie->GetMesh()->GetRelativeRotation();
        // Skipped anim frames are interpolated in component space. When the get-up turns the mesh upright, that
        // interpolation showed the old (lying-in-a-tipped-mesh) pose standing upright for a few frames.
        bSavedUpdateRateOptimizations = Zombie->GetMesh()->bEnableUpdateRateOptimizations;
        Zombie->GetMesh()->bEnableUpdateRateOptimizations = false;
        bSavedPose = true;
    }
    if (Phase != EPDZombieThrownPhase::Free) OrderTicks(*Zombie, true);
    if (Phase == EPDZombieThrownPhase::Held)
    {
        // The capsule snaps to the hand; the mesh starts from where it stood and is pulled in (UpdateVisualPose).
        HeldBlendFrom = LastMeshWorld;
        bHeldBlend = bHasLastMeshWorld;
        NextStruggleSeconds = 0.2f;
        // Limbs hang from the gripped waist while carried.
        StartBodyPhysics(*Zombie);
        // Hold() runs after this frame's visual update; put the body back where it stood right away so the
        // attach frame does not show it at the hand.
        // Teleport the limb bodies along so they are not dragged across the jump.
        if (bHeldBlend) Zombie->GetMesh()->SetWorldLocationAndRotation(HeldBlendFrom.GetLocation(), HeldBlendFrom.GetRotation(),
            false, nullptr, ETeleportType::TeleportPhysics);
    }
    if (Phase == EPDZombieThrownPhase::Flying)
    {
        bHeldBlend = false;
        bFlightVelocitySet = false;
        NextStruggleSeconds = 0.15f;
        StartBodyPhysics(*Zombie);
        // The flight pose starts face down around the waist (UpdateVisualPose at time 0). Jump there with the limb
        // bodies instead of dragging them from the carried pose.
        USkeletalMeshComponent* Mesh = Zombie->GetMesh();
        const FQuat Rotation = FQuat(FVector::RightVector, HALF_PI) * SavedMeshRotation.Quaternion();
        const FVector Pivot = FVector(0.0f, 0.0f, 111.0f) * Mesh->GetRelativeScale3D();
        Mesh->SetRelativeLocationAndRotation(FVector(0.0f, 0.0f, SavedMeshLocation.Z + Pivot.Z) - Rotation.RotateVector(Pivot), Rotation,
            false, nullptr, ETeleportType::TeleportPhysics);
    }
    if (Phase == EPDZombieThrownPhase::Free) ReturnToFree(*Zombie);
}

void UPDZombieThrownComponent::ReturnToFree(APDZombie& Zombie)
{
    if (FlightMontage)
    {
        if (auto* Anim = Zombie.GetMesh()->GetAnimInstance()) Anim->Montage_Stop(0.15f, FlightMontage);
        FlightMontage = nullptr;
    }
    // The AI resumes just before the get-up clip ends; blend the clip's last part into locomotion as it moves off.
    StopBodyPhysics(Zombie);
    if (GetUpMontage)
    {
        if (auto* Anim = Zombie.GetMesh()->GetAnimInstance())
        {
            if (bGetUpPaused) Anim->Montage_Resume(GetUpMontage);
            if (Anim->Montage_IsPlaying(GetUpMontage)) Anim->Montage_Stop(GetResumeLeadSeconds(), GetUpMontage);
        }
    }
    if (bSnapshotBlend)
    {
        if (auto* ZombieAnim = Cast<UPDZombieAnimInstance>(Zombie.GetMesh()->GetAnimInstance())) ZombieAnim->SetThrownSnapshotAlpha(0.0f);
        bSnapshotBlend = false;
    }
    OrderTicks(Zombie, false);
    GetUpMontage = nullptr;
    bGettingUp = false;
    bGetUpPaused = false;
    bHeldBlend = false;
    bHasLastMeshWorld = false;
    if (bSavedPose)
    {
        Zombie.GetMesh()->bEnableUpdateRateOptimizations = bSavedUpdateRateOptimizations;
        if (Zombie.IsAlive())
        {
            Zombie.GetMesh()->SetRelativeLocationAndRotation(SavedMeshLocation, SavedMeshRotation);
            bSavedPose = false;
        }
    }
}

void UPDZombieThrownComponent::StartBodyPhysics(APDZombie& Zombie)
{
    USkeletalMeshComponent* Mesh = Zombie.GetMesh();
    if (bBodyPhysics || !Zombie.IsAlive() || GetNetMode() == NM_DedicatedServer || !Mesh || !Mesh->GetPhysicsAsset()) return;
    // Same profile as the death ragdoll: blocks the world, ignores pawns (own capsule, players, other zombies).
    SavedMeshCollisionProfile = Mesh->GetCollisionProfileName();
    SavedMeshObjectType = Mesh->GetCollisionObjectType();
    SavedMeshCollisionEnabled = Mesh->GetCollisionEnabled();
    SavedMeshResponses = Mesh->GetCollisionResponseToChannels();
    Mesh->SetCollisionProfileName(PDThrownZombie::RagdollProfile);
    Mesh->SetAllBodiesBelowSimulatePhysics(PDThrownZombie::PelvisBone, true, false);
    Mesh->SetAllBodiesBelowPhysicsBlendWeight(PDThrownZombie::PelvisBone, 1.0f, false, false);
    // Start the limbs at the body's speed so they do not trail behind on the first frames.
    Mesh->SetAllPhysicsLinearVelocity(Zombie.GetVelocity());
    Mesh->WakeAllRigidBodies();
    bBodyPhysics = true;
}

void UPDZombieThrownComponent::StopBodyPhysics(APDZombie& Zombie)
{
    if (!bBodyPhysics) return;
    bBodyPhysics = false;
    // A zombie that died meanwhile belongs to the death ragdoll; leave its bodies alone.
    if (!Zombie.IsAlive()) return;
    USkeletalMeshComponent* Mesh = Zombie.GetMesh();
    Mesh->SetAllBodiesBelowSimulatePhysics(PDThrownZombie::PelvisBone, false, false);
    Mesh->SetAllBodiesBelowPhysicsBlendWeight(PDThrownZombie::PelvisBone, 0.0f, false, false);
    // The zombie mesh profile is "Custom" (its camera response is edited), and setting "Custom" by name keeps the
    // Ragdoll values: the mesh stayed a PhysicsBody that aim checks treat as a wall, so the zombie took no damage.
    if (SavedMeshCollisionProfile != UCollisionProfile::CustomCollisionProfileName && !SavedMeshCollisionProfile.IsNone())
    {
        Mesh->SetCollisionProfileName(SavedMeshCollisionProfile);
    }
    else
    {
        Mesh->SetCollisionObjectType(SavedMeshObjectType);
        Mesh->SetCollisionResponseToChannels(SavedMeshResponses);
        Mesh->SetCollisionEnabled(SavedMeshCollisionEnabled);
    }
}

UAnimSequence* UPDZombieThrownComponent::GetGetUpAnimation() const
{
    const auto* Elite = Cast<APDZombieElite>(Carrier);
    return Elite ? Elite->GetThrownGetUpAnimation() : FallGetUpAnimation.Get();
}

float UPDZombieThrownComponent::GetGetUpPlayRate() const
{
    const auto* Elite = Cast<APDZombieElite>(Carrier);
    return Elite ? Elite->GetThrownGetUpPlayRate() : FallGetUpPlayRate;
}

UAnimSequence* UPDZombieThrownComponent::GetFlightAnimation() const
{
    const auto* Elite = Cast<APDZombieElite>(Carrier);
    return Elite ? Elite->GetThrownFlightAnimation() : FallFlightAnimation.Get();
}

float UPDZombieThrownComponent::GetRecoverySeconds() const
{
    if (const auto* Elite = Cast<APDZombieElite>(Carrier)) return Elite->GetThrownRecoverySeconds();
    // Same as the elite's: settle, blend into the clip, then the clip. No clip: the old fixed time.
    const UAnimSequence* GetUp = FallGetUpAnimation.Get();
    return GetUp ? GetSettleSeconds() + GetGetUpBlendSeconds() + GetUp->GetPlayLength() / FMath::Max(0.1f, FallGetUpPlayRate)
                 : PDThrownZombie::FallbackRecoverySeconds + GetResumeLeadSeconds();
}

float UPDZombieThrownComponent::GetSettleSeconds() const
{
    const auto* Elite = Cast<APDZombieElite>(Carrier);
    return Elite ? Elite->GetThrownSettleSeconds() : PDThrownZombie::FallbackSettleSeconds;
}

float UPDZombieThrownComponent::GetGetUpBlendSeconds() const
{
    const auto* Elite = Cast<APDZombieElite>(Carrier);
    return Elite ? Elite->GetThrownGetUpBlendSeconds() : PDThrownZombie::FallbackGetUpBlendSeconds;
}

float UPDZombieThrownComponent::GetPullSeconds() const
{
    const auto* Elite = Cast<APDZombieElite>(Carrier);
    return Elite ? Elite->GetThrownPullSeconds() : PDThrownZombie::FallbackPullSeconds;
}

float UPDZombieThrownComponent::GetResumeLeadSeconds() const
{
    const auto* Elite = Cast<APDZombieElite>(Carrier);
    return Elite ? Elite->GetThrownResumeLeadSeconds() : PDThrownZombie::FallbackResumeLeadSeconds;
}

float UPDZombieThrownComponent::GetLyingWaistHeight() const
{
    const auto* Elite = Cast<APDZombieElite>(Carrier);
    return Elite ? Elite->GetThrownLyingWaistHeight() : PDThrownZombie::FallbackLyingWaistHeight;
}

void UPDZombieThrownComponent::BeginSlide(APDZombie& Zombie)
{
    UCharacterMovementComponent* Movement = Zombie.GetCharacterMovement();
    const auto* Elite = Cast<APDZombieElite>(Carrier);
    const float Scale = Elite ? Elite->GetThrownLandingSlideScale() : PDThrownZombie::FallbackSlideScale;
    const FVector Slide = FVector(Movement->Velocity.X, Movement->Velocity.Y, 0.0f) * Scale;
    if (bSliding || Slide.SizeSquared() < FMath::Square(PDThrownZombie::MinSlideSpeed) || !Movement->IsMovingOnGround())
    {
        Movement->StopMovementImmediately();
        Movement->DisableMovement();
        return;
    }
    // No input, only braking: walking movement carries the body along the floor (slopes, steps, walls) and replicates.
    bSliding = true;
    SavedBrakingDeceleration = Movement->BrakingDecelerationWalking;
    SavedBrakingFriction = Movement->BrakingFriction;
    bSavedSeparateBrakingFriction = Movement->bUseSeparateBrakingFriction;
    Movement->BrakingDecelerationWalking = Elite ? Elite->GetThrownLandingSlideDeceleration() : PDThrownZombie::FallbackSlideDeceleration;
    Movement->BrakingFriction = 0.0f;
    Movement->bUseSeparateBrakingFriction = true;
    Movement->Velocity = Slide;
}

void UPDZombieThrownComponent::EndSlide(APDZombie& Zombie)
{
    if (!bSliding) return;
    bSliding = false;
    UCharacterMovementComponent* Movement = Zombie.GetCharacterMovement();
    Movement->BrakingDecelerationWalking = SavedBrakingDeceleration;
    Movement->BrakingFriction = SavedBrakingFriction;
    Movement->bUseSeparateBrakingFriction = bSavedSeparateBrakingFriction;
    Movement->StopMovementImmediately();
    Movement->DisableMovement();
}

void UPDZombieThrownComponent::UpdateStruggle(USkeletalMeshComponent& Mesh, const float Scale)
{
    const auto* Elite = Cast<APDZombieElite>(Carrier);
    const float Speed = (Elite ? Elite->GetThrownStruggleSpeed() : PDThrownZombie::FallbackStruggleSpeed) * Scale;
    if (!bBodyPhysics || Speed <= 0.0f || StateSeconds < NextStruggleSeconds) return;
    const float Interval = Elite ? Elite->GetThrownStruggleInterval() : PDThrownZombie::FallbackStruggleInterval;
    NextStruggleSeconds = StateSeconds + Interval * FMath::FRandRange(0.7f, 1.3f);
    // One hand and one foot each time, never straight down, so the limbs kick and flail instead of just hanging.
    for (const FName Bone : { PDThrownZombie::HandBones[FMath::RandRange(0, 1)], PDThrownZombie::FootBones[FMath::RandRange(0, 1)] })
    {
        if (!Mesh.IsSimulatingPhysics(Bone)) continue;
        FVector Kick = FMath::VRand();
        Kick.Z = FMath::Abs(Kick.Z);
        Mesh.AddImpulse(Kick * Speed, Bone, true);
    }
}

void UPDZombieThrownComponent::BeginGetUp(APDZombie& Zombie)
{
    bGettingUp = true;
    GetUpStartSeconds = StateSeconds;
    USkeletalMeshComponent* Mesh = Zombie.GetMesh();
    const FTransform PelvisLanded = Mesh->GetSocketTransform(PDThrownZombie::PelvisBone, RTS_World);
    // Capture the lying pose (physics limbs included) and turn the physics off. The anim graph shows the snapshot and
    // blends it into the get-up clip per bone in local space, so limbs do not stretch the way a physics-weight blend
    // does (and the ~15% longer limbs of the zombie clips grow in smoothly).
    auto* ZombieAnim = Cast<UPDZombieAnimInstance>(Mesh->GetAnimInstance());
    FPoseSnapshot Lying;
    const bool bUseSnapshot = bBodyPhysics && ZombieAnim;
    if (bUseSnapshot)
    {
        Mesh->SnapshotPose(Lying);
        StopBodyPhysics(Zombie);
    }
    // The clip starts lying prone (pelvis over the root, head forward), close to the landed pose. The mesh goes back to
    // its normal transform for the clip; the small pelvis difference is removed below and eased out over the blend.
    Mesh->SetRelativeLocationAndRotation(SavedMeshLocation, SavedMeshRotation);
    GetUpFromRelative = FTransform(SavedMeshRotation, SavedMeshLocation, Mesh->GetRelativeScale3D());
    UAnimInstance* Anim = Mesh->GetAnimInstance();
    if (Anim && FlightMontage) Anim->Montage_Stop(0.0f, FlightMontage);
    FlightMontage = nullptr;
    UAnimSequence* Sequence = GetGetUpAnimation();
    if (Anim && Sequence)
    {
        // The clip holds its first frame (lying prone) while the lying pose eases into it, then plays (UpdateVisualPose).
        const bool bHoldFirstFrame = bUseSnapshot || bBodyPhysics;
        GetUpMontage = Anim->PlaySlotAnimationAsDynamicMontage(Sequence, TEXT("DefaultSlot"),
            bHoldFirstFrame ? 0.0f : 0.15f, 0.25f, GetGetUpPlayRate(), 1, -1.0f, 0.0f);
        if (GetUpMontage && bHoldFirstFrame)
        {
            Anim->Montage_Pause(GetUpMontage);
            bGetUpPaused = true;
        }
    }
    FTransform ClipPelvis;
    if (GetUpMontage && Sequence && Mesh->GetAttachParent() && PDThrownZombie::GetClipPelvisTransform(*Sequence, ClipPelvis))
    {
        // Shift and turn the mesh so the clip's first-frame pelvis starts at the landed pelvis (no jump); UpdateVisualPose
        // eases this back to the normal transform while the clip is held. The first frame is read from the animation:
        // ticking the graph here still gave the montage no weight, so it measured the standing pose and left the mesh
        // tipped over by 90 degrees, and easing that back swung the lying body 40 cm up around the feet.
        // Only the heading is matched; the remaining tilt is blended at the pelvis by the snapshot below.
        const FTransform MeshWorld = Mesh->GetComponentTransform();
        const FTransform PelvisClip = ClipPelvis * MeshWorld;
        FQuat Swing;
        FQuat Twist;
        (PelvisLanded.GetRotation() * PelvisClip.GetRotation().Inverse()).ToSwingTwist(FVector::UpVector, Swing, Twist);
        FTransform Aligned = MeshWorld;
        Aligned.SetRotation(Twist * MeshWorld.GetRotation());
        Aligned.AddToTranslation(PelvisLanded.GetLocation() - Aligned.TransformPosition(ClipPelvis.GetLocation()));
        GetUpFromRelative = Aligned.GetRelativeTransform(Mesh->GetAttachParent()->GetComponentTransform());
        GetUpFromRelative.SetScale3D(Mesh->GetRelativeScale3D());
        Mesh->SetRelativeLocationAndRotation(GetUpFromRelative.GetLocation(), GetUpFromRelative.GetRotation());
    }
    if (bUseSnapshot && Lying.bIsValid)
    {
        // The snapshot's pelvis was relative to the lying mesh transform; re-express it in the mesh's new transform so
        // the snapshot shows the body exactly where it lay.
        const int32 PelvisIndex = Lying.BoneNames.IndexOfByKey(PDThrownZombie::PelvisBone);
        const int32 RootIndex = Lying.BoneNames.IndexOfByKey(FName(TEXT("root")));
        if (PelvisIndex != INDEX_NONE && Lying.LocalTransforms.IsValidIndex(PelvisIndex))
        {
            const FTransform RootLocal = Lying.LocalTransforms.IsValidIndex(RootIndex) ? Lying.LocalTransforms[RootIndex] : FTransform::Identity;
            const FTransform PelvisComponent = PelvisLanded.GetRelativeTransform(Mesh->GetComponentTransform());
            Lying.LocalTransforms[PelvisIndex] = PelvisComponent.GetRelativeTransform(RootLocal);
        }
        // Keep the name: copying the whole snapshot would otherwise overwrite the cache entry's name with None.
        Lying.SnapshotName = UPDZombieAnimInstance::ThrownSnapshotName;
        ZombieAnim->AddPoseSnapshot(UPDZombieAnimInstance::ThrownSnapshotName) = Lying;
        ZombieAnim->SetThrownSnapshotAlpha(1.0f);
        bSnapshotBlend = true;
        // The pelvis measurement above evaluated the clip's first frame; evaluate again so this frame already shows
        // the lying snapshot (otherwise the clip pose flashes for one frame).
        Mesh->TickAnimation(0.0f, false);
        Mesh->RefreshBoneTransforms();
    }
}

void UPDZombieThrownComponent::BeginRecovery()
{
    APDZombie* Zombie = Body();
    if (!Zombie) return;
    BeginSlide(*Zombie);
    SetPhase(EPDZombieThrownPhase::Recovering);
    ApplyLandingDamage(*Zombie);
}

void UPDZombieThrownComponent::ApplyLandingDamage(APDZombie& Zombie)
{
    // Once per throw. The carrier is the instigator, so the zombie does not turn on it and no player gets the kill.
    // A zombie this kills is released next tick and left to the death ragdoll (StopBodyPhysics skips dead bodies).
    const float Damage = LandingSelfDamage;
    LandingSelfDamage = 0.0f;
    if (!Zombie.HasAuthority() || Damage <= 0.0f || !Zombie.IsAlive()) return;
    UAbilitySystemComponent* Target = Zombie.GetPDAbilitySystemComponent();
    UAbilitySystemComponent* Source = IsValid(Carrier) ? Carrier->GetPDAbilitySystemComponent() : nullptr;
    if (!Target) return;
    const bool bApplied = UPDGE_Damage::ApplyDamage(Source ? *Source : *Target, *Target, Damage, IsValid(Carrier) ? Carrier.Get() : &Zombie);
    UE_LOG(LogTemp, Display, TEXT("Thrown zombie %s landed: self damage=%.0f applied=%d alive=%d"),
        *Zombie.GetName(), Damage, bApplied, Zombie.IsAlive());
}

void UPDZombieThrownComponent::Release(const AActor* By)
{
    APDZombie* Zombie = Body();
    if (!Zombie || !Zombie->HasAuthority() || !IsReserved()) return;
    // A carrier only lets go of a zombie it still has: not one another elite took meanwhile, and not one already
    // flying or getting up (cutting that short stood it up mid-recovery).
    if (By && (By != Carrier.Get() || Phase == EPDZombieThrownPhase::Flying || Phase == EPDZombieThrownPhase::Recovering)) return;
    EndSlide(*Zombie);
    Zombie->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
    Zombie->GetCapsuleComponent()->OnComponentHit.RemoveDynamic(this, &ThisClass::HandleHit);
    Zombie->GetCapsuleComponent()->IgnoreActorWhenMoving(Carrier, false);
    if (IsValid(Carrier)) Carrier->GetCapsuleComponent()->IgnoreActorWhenMoving(Zombie, false);
    if (Zombie->IsAlive())
    {
        Zombie->SetActorRotation(FRotator(0.0f, Zombie->GetActorRotation().Yaw, 0.0f));
        Zombie->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        if (bMovementSaved)
        {
            Zombie->GetCharacterMovement()->bOrientRotationToMovement = bSavedOrientToMovement;
            Zombie->GetCharacterMovement()->SetMovementMode(static_cast<EMovementMode>(SavedMovementMode));
        }
        if (AAIController* AI = Cast<AAIController>(Zombie->GetController()))
        {
            if (auto* Crowd = Cast<UCrowdFollowingComponent>(AI->GetPathFollowingComponent()); Crowd && bCrowdStateSaved)
                Crowd->SetCrowdSimulationState(static_cast<ECrowdSimulationState>(SavedCrowdState));
            if (UBrainComponent* Brain = AI->GetBrainComponent(); Brain && bPausedBrain) Brain->ResumeLogic(TEXT("Elite zombie released"));
            // Back on its feet next to the player it was thrown at: go after that player right away (a clue at the
            // player's position is approached at chase pace; seeing the player then turns it into a chase).
            if (auto* ZombieAI = Cast<APDZombieController>(AI); ZombieAI && ChaseTarget.IsValid()) ZombieAI->NoticeDamageSource(*ChaseTarget);
        }
    }
    if (bFallDamageSuppressed)
    {
        Zombie->SetFallDamageEnabled(bSavedFallDamage);
        bFallDamageSuppressed = false;
    }
    FallGetUpAnimation = nullptr;
    FallFlightAnimation = nullptr;
    ChaseTarget.Reset();
    LandingSelfDamage = 0.0f;
    ImpactDamage = 0.0f;
    ImpactPenetration = 0.0f;
    bPausedBrain = false;
    bMovementSaved = false;
    bCrowdStateSaved = false;
    SetPhase(EPDZombieThrownPhase::Free);
    Carrier = nullptr;
}

void UPDZombieThrownComponent::Drop(APDZombie& Zombie)
{
    Zombie.DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
    Zombie.GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Zombie.GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    ExpectedFlightSeconds = 0.0f;
    // Dropped, not thrown: nothing left over from the last throw hurts a player it falls on, or the zombie itself.
    ImpactDamage = 0.0f;
    ImpactPenetration = 0.0f;
    LandingSelfDamage = 0.0f;
    bHitApplied = false;
    SetPhase(EPDZombieThrownPhase::Flying);
    PreviousLocation = Zombie.GetActorLocation();
}

void UPDZombieThrownComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    APDZombie* Zombie = Body();
    if (!Zombie || !IsReserved()) return;
    if (!OrderedCarrierMesh.IsValid()) OrderTicks(*Zombie, true);
    StateSeconds += DeltaTime;
    if (Zombie->HasAuthority())
    {
        if (!Zombie->IsAlive()) { Release(); return; }
        // Called over but never picked up (elite died, gave up without releasing): back to its own AI.
        if (Phase == EPDZombieThrownPhase::Summoned && (!IsValid(Carrier) || !Carrier->IsAlive() || StateSeconds > PDThrownZombie::SummonTimeoutSeconds))
        {
            Release();
            return;
        }
        const bool bAttached = Phase == EPDZombieThrownPhase::Preparing || Phase == EPDZombieThrownPhase::Held;
        if (bAttached)
        {
            // Let go if the carrier is gone or stopped holding it. An elite confirms the hold on every update (KeepHeldBy),
            // so a long carry (walks to other throwing spots, retried tosses) has no fixed limit; other carriers get a
            // fixed time.
            const auto* HoldingElite = Cast<APDZombieElite>(Carrier);
            SecondsSinceHeldHeartbeat += FMath::Min(DeltaTime, PDThrownZombie::MaxHeartbeatStep);
            const bool bNotHeld = HoldingElite ? SecondsSinceHeldHeartbeat > HoldingElite->GetHeldHeartbeatTimeoutSeconds()
                                               : StateSeconds > PDThrownZombie::FallbackMaxHeldSeconds;
            if (!IsValid(Carrier) || !Carrier->IsAlive() || bNotHeld) Drop(*Zombie);
        }
        if (Phase == EPDZombieThrownPhase::Flying)
        {
            // One swept hit on a player during flight. Zombie capsule still collides with the world.
            FCollisionQueryParams Params(SCENE_QUERY_STAT(PDThrownZombie), false, Zombie);
            if (IsValid(Carrier)) Params.AddIgnoredActor(Carrier);
            TArray<FHitResult> Hits;
            GetWorld()->SweepMultiByChannel(Hits, PreviousLocation, Zombie->GetActorLocation(), FQuat::Identity,
                ECC_Pawn, FCollisionShape::MakeCapsule(Zombie->GetCapsuleComponent()->GetScaledCapsuleRadius(),
                    Zombie->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), Params);
            for (const FHitResult& Hit : Hits)
            {
                ApplyImpact(Hit.GetActor());
            }
            PreviousLocation = Zombie->GetActorLocation();
            // The slide and the get-up start on the ground only: started in the air (the old 5 s timeout), the landing
            // turned movement off and left the body hanging there until it was released.
            const UCharacterMovementComponent* Movement = Zombie->GetCharacterMovement();
            if (StateSeconds > 0.15f && Movement->IsMovingOnGround()) BeginRecovery();
            else if (StateSeconds > PDThrownZombie::MaxFlightSeconds &&
                (!Movement->IsFalling() || Movement->Velocity.SizeSquared() < FMath::Square(PDThrownZombie::StuckFallSpeed)))
            {
                // Long after the throw and not falling any more (caught on something it cannot stand on): back to its
                // AI where it is. A long fall keeps flying until it lands.
                Release();
                return;
            }
        }
        if (Phase == EPDZombieThrownPhase::Recovering)
        {
            // The slide ends when it has braked to a stop, or on the floor before the get-up starts.
            const UCharacterMovementComponent* Movement = Zombie->GetCharacterMovement();
            if (bSliding && Movement->IsMovingOnGround() && (Movement->Velocity.SizeSquared2D() < FMath::Square(PDThrownZombie::SlideStopSpeed) ||
                StateSeconds >= GetSettleSeconds())) EndSlide(*Zombie);
            const float Recovery = GetRecoverySeconds() - GetResumeLeadSeconds();
            if (StateSeconds >= Recovery) { Release(); return; }
        }
    }
    if (bSavedPose && Zombie->IsAlive()) UpdateVisualPose(*Zombie);
}

void UPDZombieThrownComponent::UpdateVisualPose(APDZombie& Zombie)
{
    USkeletalMeshComponent* Mesh = Zombie.GetMesh();
    const bool bFlying = Phase == EPDZombieThrownPhase::Flying;
    const bool bRecovering = Phase == EPDZombieThrownPhase::Recovering;
    if (bFlying && !FlightMontage)
    {
        auto* Anim = Mesh->GetAnimInstance();
        UAnimSequence* Sequence = GetFlightAnimation();
        if (Anim && Sequence && StateSeconds < Sequence->GetPlayLength())
            FlightMontage = Anim->PlaySlotAnimationAsDynamicMontage(Sequence, TEXT("DefaultSlot"),
                0.08f, 0.24f, 1.0f, 1, -1.0f, StateSeconds);
    }
    if (bFlying && bBodyPhysics && !bFlightVelocitySet && Zombie.GetVelocity().SizeSquared() > FMath::Square(100.0f))
    {
        // The limbs were still at the carried speed and got dragged behind the launched waist (joints pulled apart).
        Mesh->SetAllPhysicsLinearVelocity(Zombie.GetVelocity());
        bFlightVelocitySet = true;
    }
    if (Phase == EPDZombieThrownPhase::Held || bFlying) UpdateStruggle(*Mesh, bFlying ? 0.5f : 1.0f);
    if (bRecovering && !bGettingUp && StateSeconds >= GetSettleSeconds()) BeginGetUp(Zombie);
    if (bGettingUp)
    {
        // Ease the lying pose into the clip's held first frame (anim-graph snapshot blend, or the physics weight when
        // there is no snapshot) and the pelvis-matching offset back to the normal mesh transform, then play the clip.
        const float Blend = FMath::Max(0.05f, GetGetUpBlendSeconds());
        const float Alpha = FMath::SmoothStep(0.0f, 1.0f, (StateSeconds - GetUpStartSeconds) / Blend);
        if (bSnapshotBlend)
        {
            if (auto* ZombieAnim = Cast<UPDZombieAnimInstance>(Mesh->GetAnimInstance())) ZombieAnim->SetThrownSnapshotAlpha(1.0f - Alpha);
            if (Alpha >= 1.0f) bSnapshotBlend = false;
        }
        else if (bBodyPhysics)
        {
            if (Alpha >= 1.0f) StopBodyPhysics(Zombie);
            else Mesh->SetAllBodiesBelowPhysicsBlendWeight(PDThrownZombie::PelvisBone, 1.0f - Alpha, false, false);
        }
        if (!bBodyPhysics && !bSnapshotBlend && bGetUpPaused)
        {
            if (auto* Anim = Mesh->GetAnimInstance(); Anim && GetUpMontage) Anim->Montage_Resume(GetUpMontage);
            bGetUpPaused = false;
        }
        Mesh->SetRelativeLocationAndRotation(FMath::Lerp(GetUpFromRelative.GetLocation(), SavedMeshLocation, Alpha),
            FQuat::Slerp(GetUpFromRelative.GetRotation(), SavedMeshRotation.Quaternion(), Alpha));
        return;
    }
    if (Phase == EPDZombieThrownPhase::Preparing || Phase == EPDZombieThrownPhase::Summoned)
    {
        // Walk over / stand (AI paused) until the hand reaches it; remember where the body is for the pull-in.
        Mesh->SetRelativeLocationAndRotation(SavedMeshLocation, SavedMeshRotation);
        LastMeshWorld = Mesh->GetComponentTransform();
        bHasLastMeshWorld = true;
        return;
    }
    const FQuat Standing = SavedMeshRotation.Quaternion();
    const FQuat Prone = FQuat(FVector::RightVector, HALF_PI) * Standing;
    const float GroundZ = -Zombie.GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
    FQuat Rotation = Prone;
    FVector Location(0.0f, 0.0f, GroundZ + 22.0f);
    if (bFlying || bRecovering)
    {
        // Rotate only the mesh around its waist. The upright gameplay capsule follows the original arc.
        const FVector Pivot = FVector(0.0f, 0.0f, 111.0f) * Mesh->GetRelativeScale3D();
        if (bFlying)
        {
            // One forward flip at a steady rate (a tumbling body does not speed up or slow down) timed to come down face
            // down; the old fixed 1.05 s eased turn landed short throws standing and tipped them over on the ground.
            const auto* Elite = Cast<APDZombieElite>(Carrier);
            const float MaxSpin = FMath::DegreesToRadians(Elite ? Elite->GetThrownMaxSpinDegreesPerSecond() : PDThrownZombie::FallbackMaxSpinDegreesPerSecond);
            const float Spin = ComputeFlightSpin(StateSeconds, ExpectedFlightSeconds > 0.0f ? ExpectedFlightSeconds : PDThrownZombie::DefaultFlightSeconds, MaxSpin);
            const float Turn = Spin / UE_TWO_PI;
            const float Pitch = HALF_PI + Spin;
            const float Roll = FMath::DegreesToRadians(24.0f) * FMath::Sin(PI * Turn);
            Rotation = FQuat(FVector::ForwardVector, Roll) * FQuat(FVector::RightVector, Pitch) * Standing;
            Location = FVector(0.0f, 0.0f, SavedMeshLocation.Z + Pivot.Z) - Rotation.RotateVector(Pivot);
        }
        else
        {
            // Lie face down, head toward the throw. The waist stays high enough that the limbs are not pressed into
            // the floor (16 cm pushed the thighs and arms apart from the pinned pelvis); the get-up start matches the
            // clip's pelvis to wherever this pelvis is.
            Rotation = FQuat::Slerp(LandingRotation, Prone, FMath::SmoothStep(0.0f, 1.0f, StateSeconds / 0.18f));
            Location = FVector(0.0f, 0.0f, GroundZ + GetLyingWaistHeight()) - Rotation.RotateVector(Pivot);
        }
    }
    else if (Phase == EPDZombieThrownPhase::Held && IsValid(Carrier) && Carrier->GetMesh())
    {
        // Waist in the hand, lying face down with the head toward where the carrier faces (the throw direction).
        // Only the hand position is followed, not its rotation, so wrist turns in the carrier's clips do not swing
        // the body, and the throw starts from the same orientation the flight uses.
        const FQuat Yaw = FRotator(0.0f, Carrier->GetActorRotation().Yaw, 0.0f).Quaternion();
        const FQuat HeldRotation = Yaw * FQuat(FVector::RightVector, HALF_PI) * SavedMeshRotation.Quaternion();
        const FVector Waist = FVector(0.0f, 0.0f, 111.0f) * Mesh->GetComponentScale();
        const FVector HeldLocation = Carrier->GetMesh()->GetSocketLocation(TEXT("hand_r")) - HeldRotation.RotateVector(Waist);
        const float Pull = FMath::SmoothStep(0.0f, 1.0f, StateSeconds / FMath::Max(0.05f, GetPullSeconds()));
        if (bHeldBlend && Pull < 1.0f)
        {
            // Move the body from where it stood into the hand instead of snapping it there.
            Mesh->SetWorldLocationAndRotation(FMath::Lerp(HeldBlendFrom.GetLocation(), HeldLocation, Pull),
                FQuat::Slerp(HeldBlendFrom.GetRotation(), HeldRotation, Pull));
            return;
        }
        bHeldBlend = false;
        Mesh->SetWorldLocationAndRotation(HeldLocation, HeldRotation);
        return;
    }
    Mesh->SetRelativeLocationAndRotation(Location, Rotation);
}

void UPDZombieThrownComponent::HandleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
    UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit)
{
    // Character movement stops at capsule contact before the follow-up sweep can reach it.
    ApplyImpact(OtherActor);
}

void UPDZombieThrownComponent::ApplyImpact(AActor* Other)
{
    APDZombie* Zombie = Body();
    APDCharacterBase* Player = Cast<APDCharacterBase>(Other);
    // A dropped zombie (not thrown) carries no impact damage.
    if (!Zombie || !Zombie->HasAuthority() || Phase != EPDZombieThrownPhase::Flying || bHitApplied || ImpactDamage <= 0.0f ||
        !Player || !Player->IsPlayerControlled() || !Player->IsAlive() || !IsValid(Carrier)) return;
    auto* Source = Carrier->GetPDAbilitySystemComponent();
    auto* Target = Player->GetPDAbilitySystemComponent();
    if (!Source || !Target) return;
    bHitApplied = UPDGE_Damage::ApplyDamage(*Source, *Target, ImpactDamage, Zombie, ImpactPenetration);
    UE_LOG(LogTemp, Display, TEXT("Elite zombie impact %s -> %s damage=%.0f applied=%d"),
        *Zombie->GetName(), *Player->GetName(), ImpactDamage, bHitApplied);
}

void UPDZombieThrownComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    Release();
    Super::EndPlay(Reason);
}

void UPDZombieThrownComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UPDZombieThrownComponent, Phase);
    DOREPLIFETIME(UPDZombieThrownComponent, Carrier);
    DOREPLIFETIME(UPDZombieThrownComponent, ExpectedFlightSeconds);
    DOREPLIFETIME(UPDZombieThrownComponent, FallGetUpAnimation);
    DOREPLIFETIME(UPDZombieThrownComponent, FallFlightAnimation);
    DOREPLIFETIME(UPDZombieThrownComponent, FallGetUpPlayRate);
}
