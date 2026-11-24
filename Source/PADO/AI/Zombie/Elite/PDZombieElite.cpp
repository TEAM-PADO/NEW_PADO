#include "PDZombieElite.h"

#include "PDZombieThrownComponent.h"
#include "AI/Zombie/PDZombieController.h"
#include "Character/PDHealthComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "BrainComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "Net/UnrealNetwork.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDZombieElite, Log, All);

namespace
{
    /** Feet this much above the elite's feet: standing on something (a crate, a roof), not on its floor. A zombie up
     *  there (already thrown onto it) is not taken either. */
    constexpr float RaisedHeight = 40.0f;
    constexpr float MeleeCheckInterval = 0.5f;
    /** Once out of reach, the target must come this much back inside it before it counts as reachable (no flicker). */
    constexpr float MeleeReachHysteresis = 30.0f;
    /** The target moving this far from where the stall was noticed gives melee another try. */
    constexpr float MeleeStallResetDistance = 80.0f;
    constexpr float StallStandingSpeed = 30.0f;
    /** Already this close to the closest swing spot: stepping over would not help, so it throws instead. */
    constexpr float MeleeApproachTolerance = 40.0f;
    constexpr float MeleeApproachAcceptance = 15.0f;
    constexpr float MeleeApproachTimeout = 2.0f;
    /** Floor points searched around the spot under a raised target for the closest one it can walk to. */
    constexpr float MeleeSearchRadii[] = { 0.0f, 60.0f, 120.0f, 180.0f, 240.0f, 320.0f };
    constexpr int32 MeleeSearchDirections = 12;
    constexpr int32 MaxMeleePathChecks = 6;
    /** Head room the elite needs above a floor point for it to count as a place to stand (not under the crate). */
    constexpr float MeleeOverheadClearance = 220.0f;
    constexpr float ThrowArcStep = 1.0f / 24.0f;
    constexpr float SpotAcceptance = 65.0f;
    constexpr float StandoffReplanInterval = 1.0f;
    /** Throwing-spot search: rings between the standoff distances x directions; only the nearest few get the full checks. */
    constexpr int32 SpotRings = 3;
    constexpr int32 SpotDirections = 16;
    constexpr int32 MaxSpotArcChecks = 14;
    constexpr int32 MaxSpotPathChecks = 6;
    /** A walk to a zombie farther than SeekRadius gets this much extra time per cm (both walk toward each other). */
    constexpr float FetchSecondsPerCm = 1.0f / 400.0f;
    constexpr float StandingSpeed = 20.0f;
}

APDZombieElite::APDZombieElite(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer) {}

void APDZombieElite::BeginPlay()
{
    Super::BeginPlay();
    if (UPDHealthComponent* Health = GetHealthComponent())
    {
        if (USkeletalMeshComponent* Body = Health->GetRagdollMesh(); Body && !Body->IsUsingAbsoluteScale())
        {
            const FVector WorldScale = Body->GetComponentScale();
            if (!WorldScale.Equals(Body->GetRelativeScale3D()))
            {
                // The capsule supplies the elite's size. Keep that size when Health detaches the mesh,
                // so Chaos does not scale the existing bodies and joint offsets a second time.
                Body->SetUsingAbsoluteScale(true);
                Body->SetWorldScale3D(WorldScale);
                Body->RecreatePhysicsState();
            }
        }
        Health->OnRagdollStarted.AddUObject(this, &ThisClass::PreserveRagdollJointLengths);
    }
    if (!HasAuthority()) return;
    PartyHealth.Bind(*this, PartyHealthMultipliers);
    OnZombieDied.AddDynamic(this, &ThisClass::HandleEliteDeath);
    LastUpdateTime = GetWorld()->GetTimeSeconds();
    GetWorldTimerManager().SetTimer(AbilityTimer, this, &ThisClass::UpdateAbility, 0.033f, true);
}

void APDZombieElite::PreserveRagdollJointLengths()
{
    UPDHealthComponent* Health = GetHealthComponent();
    USkeletalMeshComponent* Body = Health ? Health->GetRagdollMesh() : nullptr;
    const UPhysicsAsset* PhysicsAsset = Body ? Body->GetPhysicsAsset() : nullptr;
    if (!PhysicsAsset || !Body->IsSimulatingPhysics()) return;

    // Keep the joint anchors together while retaining the authored angular limits.
    // Update the elite's live constraints, since the base zombie shares the physics asset.
    for (int32 Index = 0; Index < PhysicsAsset->ConstraintSetup.Num(); ++Index)
    {
        if (FConstraintInstance* Joint = Body->GetConstraintInstanceByIndex(Index))
        {
            const int32 ChildIndex = Body->GetBoneIndex(Joint->GetChildBoneName());
            const int32 ParentIndex = Body->GetBoneIndex(Joint->GetParentBoneName());
            if (ChildIndex != INDEX_NONE && ParentIndex != INDEX_NONE)
            {
                // Reuse the animated joint position at death. The shared physics asset
                // was fitted to the normal zombie's reference pose.
                const FVector ChildPosition = Body->GetBoneTransform(ChildIndex).GetLocation();
                const FTransform ParentTransform = Body->GetBoneTransform(ParentIndex);
                Joint->SetRefPosition(EConstraintFrame::Frame1, FVector::ZeroVector);
                Joint->SetRefPosition(EConstraintFrame::Frame2, ParentTransform.InverseTransformPositionNoScale(ChildPosition));
            }
            Joint->SetLinearLimits(LCM_Locked, LCM_Locked, LCM_Locked, 0.0f);
        }
    }
}

bool APDZombieElite::CanThrowAt(const AActor* Target, bool bAllowCloseElevated) const
{
    const APDCharacterBase* Victim = Cast<APDCharacterBase>(Target);
    if (!Victim || !Victim->IsAlive() || !Victim->IsPlayerControlled()) return false;
    const float Distance = FVector::Dist(GetActorLocation(), Target->GetActorLocation());
    const bool bElevated = IsElevatedTarget(*Target);
    if (Distance > MaximumThrowRange || (Distance < MinimumThrowRange && !(bElevated && bAllowCloseElevated))) return false;
    // An elevated target known to the AI can be reached over a ledge even if the direct ray is blocked.
    if (bElevated) return true;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(PDEliteSight), false, this);
    Params.AddIgnoredActor(Target);
    return !GetWorld()->LineTraceTestByChannel(GetPawnViewLocation(), Target->GetActorLocation(), ECC_Visibility, Params);
}

bool APDZombieElite::IsElevatedTarget(const AActor& Target) const
{
    // Higher than its melee reaches (the same height test as CanStartAttack): throws may take the steep arc.
    return Target.GetActorLocation().Z - GetActorLocation().Z > GetStats().MaxAttackHeightDifference;
}

bool APDZombieElite::UpdateMeleeStall(const AActor& Target, const float DeltaSeconds)
{
    const APawn* TargetPawn = Cast<APawn>(&Target);
    const FVector TargetFeet = TargetPawn ? TargetPawn->GetNavAgentLocation() : Target.GetActorLocation();
    const bool bRaised = TargetFeet.Z - GetNavAgentLocation().Z >= RaisedHeight;
    if (StallTarget.Get() != &Target || !bRaised || FVector::Dist(TargetFeet, StallTargetFeet) > MeleeStallResetDistance)
    {
        StallTarget = &Target;
        StallTargetFeet = TargetFeet;
        StallSeconds = 0.0f;
        bStallBlocked = false;
    }
    if (!bRaised || bStallBlocked) return bStallBlocked;
    // The path toward a crate can end where no swing reaches (a partial path stops along its side, or a swing pushed
    // it back a little). Standing there staring up at the player: first step to the closest spot a swing reaches
    // from; still stuck after that, go for a zombie instead.
    const bool bStanding = GetVelocity().SizeSquared2D() < FMath::Square(StallStandingSpeed);
    if (IsAttacking()) bMeleeApproachTried = false;
    StallSeconds = IsAttacking() || !bStanding ? 0.0f : StallSeconds + DeltaSeconds;
    if (StallSeconds < StuckMeleeSeconds) return false;
    StallSeconds = 0.0f;
    if (!bMeleeApproachTried && bHasMeleeClosest && !bCachedMeleeBlocked &&
        FVector::DistSquared2D(GetNavAgentLocation(), MeleeClosest) > FMath::Square(MeleeApproachTolerance))
    {
        bMeleeApproachTried = true;
        BeginMeleeApproach();
        return false;
    }
    bStallBlocked = true;
    UE_LOG(LogPDZombieElite, Verbose, TEXT("%s stood %.1f s under %s without a swing: throws instead"), *GetName(), StuckMeleeSeconds, *Target.GetName());
    return true;
}

void APDZombieElite::BeginMeleeApproach()
{
    auto* AI = GetController<APDZombieController>();
    if (!AI) return;
    // Keep the StateTree's chase from pulling it back to where it stood while it steps over.
    CancelTurn();
    PauseBrain();
    SetMovementPace(true);
    if (AI->MoveToLocation(MeleeClosest, MeleeApproachAcceptance, false, true, false, false, {}, false) == EPathFollowingRequestResult::Failed)
    {
        if (UBrainComponent* Brain = AI->GetBrainComponent(); Brain && bBrainPaused) Brain->ResumeLogic(TEXT("Elite melee approach failed"));
        bBrainPaused = false;
        return;
    }
    SetPhase(EPDZombieElitePhase::MeleeApproach);
    UE_LOG(LogPDZombieElite, Verbose, TEXT("%s steps to %s to reach its target"), *GetName(), *MeleeClosest.ToCompactString());
}

bool APDZombieElite::IsMeleeBlockedTarget(const AActor& Target)
{
    const float Now = GetWorld()->GetTimeSeconds();
    if (MeleeCheckTarget.Get() == &Target && Now < NextMeleeCheckAt) return bCachedMeleeBlocked;
    const bool bWasBlocked = MeleeCheckTarget.Get() == &Target && bCachedMeleeBlocked;
    MeleeCheckTarget = &Target;
    NextMeleeCheckAt = Now + MeleeCheckInterval;
    bCachedMeleeBlocked = false;
    bHasMeleeClosest = false;
    const APawn* TargetPawn = Cast<APawn>(&Target);
    const FVector TargetFeet = TargetPawn ? TargetPawn->GetNavAgentLocation() : Target.GetActorLocation();
    const FVector Feet = GetNavAgentLocation();
    // On its own floor (or below): ordinary chase and melee.
    if (TargetFeet.Z - Feet.Z < RaisedHeight) return false;
    auto* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    const ANavigationData* Nav = Navigation ? Navigation->GetNavDataForProps(GetNavAgentPropertiesRef(), Feet) : nullptr;
    if (!Nav) return false;
    const auto CanWalkTo = [&](const FVector& Location)
    {
        FPathFindingQuery Query(this, *Nav, Feet, Location);
        Query.SetAllowPartialPaths(false);
        return Navigation->TestPathSync(Query);
    };
    // Stairs (or any walkable way) up to where the target stands: chase up there and melee.
    FNavLocation OnTop;
    if (Navigation->ProjectPointToNavigation(TargetFeet, OnTop, FVector(100.0, 100.0, 100.0), Nav) && CanWalkTo(OnTop.Location)) return false;
    // Otherwise the closest place it can walk to on its own floor: points around the spot under the target, nearest
    // first, the first one with a full path. (A partial path's end was 3.5 m along the crate side, and the navmesh
    // nearest the spot under the crate was a sealed patch inside it.)
    TArray<FVector> Points;
    for (const float Radius : MeleeSearchRadii)
    {
        const int32 Steps = Radius > 0.0f ? MeleeSearchDirections : 1;
        for (int32 Step = 0; Step < Steps; ++Step)
        {
            FNavLocation Point;
            const FVector Probe = FVector(TargetFeet.X, TargetFeet.Y, Feet.Z) + FRotator(0.0f, 360.0f * Step / Steps, 0.0f).Vector() * Radius;
            if (Navigation->ProjectPointToNavigation(Probe, Point, FVector(25.0, 25.0, 100.0), Nav)) Points.Add(Point.Location);
        }
    }
    Points.Sort([&TargetFeet](const FVector& A, const FVector& B) { return FVector::DistSquared2D(A, TargetFeet) < FVector::DistSquared2D(B, TargetFeet); });
    // Points with something right overhead lie inside or under the crate (its sealed patch): skip them before the
    // path tests, which they would all fail.
    FCollisionQueryParams Overhead(SCENE_QUERY_STAT(PDEliteMeleeOverhead), false, this);
    Overhead.AddIgnoredActor(&Target);
    const FVector* Closest = nullptr;
    int32 PathChecks = 0;
    for (const FVector& Point : Points)
    {
        if (PathChecks >= MaxMeleePathChecks) break;
        if (GetWorld()->LineTraceTestByChannel(Point + FVector(0.0, 0.0, 20.0), Point + FVector(0.0, 0.0, MeleeOverheadClearance),
            ECC_Visibility, Overhead)) continue;
        ++PathChecks;
        if (CanWalkTo(Point))
        {
            Closest = &Point;
            break;
        }
    }
    if (!Closest)
    {
        UE_LOG(LogPDZombieElite, Verbose, TEXT("%s melee reach check: nowhere near %s to walk to (%d points)"), *GetName(),
            *TargetFeet.ToCompactString(), Points.Num());
        bCachedMeleeBlocked = true;
        return true;
    }
    const FVector End = *Closest;
    MeleeClosest = End;
    bHasMeleeClosest = true;
    // Standing there, could it start a swing (CanStartAttack: surface distance within the attack start range, height
    // difference within the limit)? Once blocked, the target has to come a little closer again to count as reachable.
    const float Reach = GetStats().AttackStartRange + GetCapsuleComponent()->GetScaledCapsuleRadius() + Target.GetSimpleCollisionRadius() -
        (bWasBlocked ? MeleeReachHysteresis : 0.0f);
    const float HeightGap = Target.GetActorLocation().Z - (End.Z + (GetActorLocation().Z - Feet.Z));
    const float Distance = FVector::Dist2D(End, TargetFeet);
    bCachedMeleeBlocked = Distance > Reach || HeightGap > GetStats().MaxAttackHeightDifference;
    UE_LOG(LogPDZombieElite, Verbose, TEXT("%s melee reach check: closest=%s distance=%.0f reach=%.0f height=%.0f/%.0f blocked=%d"),
        *GetName(), *End.ToCompactString(), Distance, Reach, HeightGap, GetStats().MaxAttackHeightDifference, bCachedMeleeBlocked);
    return bCachedMeleeBlocked;
}

bool APDZombieElite::FindClearThrow(const FVector& Start, const AActor& Target, const APDZombie& Donor, FVector& OutVelocity) const
{
    return FindClearThrow(Start, Target, *Donor.GetCapsuleComponent(), &Donor, OutVelocity);
}

bool APDZombieElite::FindClearThrow(const FVector& Start, const AActor& Target, const UCapsuleComponent& Capsule, const AActor* Donor,
    FVector& OutVelocity, const bool bAllowHighArc) const
{
    const float Gravity = -GetCharacterMovement()->GetGravityZ();
    // Aim at the torso so the capsule can reach a player standing on the landing surface.
    const FVector Body = Target.GetActorLocation() + FVector(0.0, 0.0, ThrowAimHeight);
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule.GetScaledCapsuleRadius(), Capsule.GetScaledCapsuleHalfHeight());
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PDEliteThrowArc), false, this);
    if (Donor) Query.AddIgnoredActor(Donor);
    Query.AddIgnoredActor(&Target);
    FCollisionResponseParams Response(Capsule.GetCollisionResponseToChannels());
    // Moving characters can change position during windup. Trace against the level and props.
    Response.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
    const auto IsClear = [&](const FVector& Velocity, const float FlightTime)
    {
        if (FlightTime <= 0.0f || FlightTime > 5.0f) return false;
        const int32 Steps = FMath::CeilToInt(FlightTime / ThrowArcStep);
        FVector Previous = Start;
        for (int32 Step = 1; Step <= Steps; ++Step)
        {
            const double Time = FlightTime * Step / Steps;
            const FVector Next = Start + Velocity * Time - FVector(0.0, 0.0, 0.5 * Gravity * Time * Time);
            if (GetWorld()->SweepTestByChannel(Previous, Next, FQuat::Identity, Capsule.GetCollisionObjectType(), Shape, Query, Response))
                return false;
            Previous = Next;
        }
        return true;
    };
    // A visible arc at the preferred launch angle, then a steeper and a flatter one; standing at a throwing spot under a
    // high target also the steep angle. Each aims where the target will be when the zombie comes down (its walking
    // velocity over the flight), a little past it.
    TArray<float, TInlineAllocator<4>> Angles = { ThrowArcAngleDegrees, ThrowArcAngleDegrees + ThrowArcAngleStep,
        ThrowArcAngleDegrees - ThrowArcAngleStep };
    if (bAllowHighArc && IsElevatedTarget(Target)) Angles.Add(ThrowHighArcAngleDegrees);
    const FVector TargetVelocity = Target.GetVelocity();
    for (const float Angle : Angles)
    {
        FVector Velocity;
        float Seconds = 0.0f;
        if (Angle <= 1.0f || !ComputeAngledThrowVelocity(Start, Body, Angle, Gravity, Velocity, Seconds)) continue;
        const FVector Aim = ComputeLeadAim(Body, TargetVelocity, Seconds, ThrowLeadScale, ThrowLeadMaxDistance, ThrowAimBeyond, Start);
        if (!ComputeAngledThrowVelocity(Start, Aim, Angle, Gravity, Velocity, Seconds) || Velocity.Size() > ZombieThrowSpeed) continue;
        if (!IsClear(Velocity, Seconds)) continue;
        OutVelocity = Velocity;
        return true;
    }
    return false;
}

bool APDZombieElite::ComputeAngledThrowVelocity(const FVector& Start, const FVector& End, const float AngleDegrees, const float Gravity,
    FVector& OutVelocity, float& OutSeconds)
{
    // Launch at AngleDegrees above the horizontal: speed from d*tan(a) - h = g*d^2 / (2*v^2*cos^2(a)).
    const FVector Delta = End - Start;
    const double Flat = Delta.Size2D();
    const double Angle = FMath::DegreesToRadians(FMath::Clamp(AngleDegrees, 1.0f, 89.0f));
    const double Rise = Flat * FMath::Tan(Angle) - Delta.Z;
    if (Flat < 1.0 || Rise <= 1.0 || Gravity <= 0.0f) return false;
    const double Speed = FMath::Sqrt(Gravity * Flat * Flat / (2.0 * FMath::Square(FMath::Cos(Angle)) * Rise));
    OutVelocity = Delta.GetSafeNormal2D() * (Speed * FMath::Cos(Angle)) + FVector(0.0, 0.0, Speed * FMath::Sin(Angle));
    OutSeconds = static_cast<float>(Flat / (Speed * FMath::Cos(Angle)));
    return true;
}

FVector APDZombieElite::ComputeLeadAim(const FVector& TargetPoint, const FVector& TargetVelocity, const float FlightSeconds, const float LeadScale,
    const float MaxLead, const float Beyond, const FVector& From)
{
    // Where it walks to over the flight (on the ground plane, capped), then a little farther along the throw.
    FVector Lead(TargetVelocity.X, TargetVelocity.Y, 0.0);
    Lead = (Lead * (FlightSeconds * LeadScale)).GetClampedToMaxSize(MaxLead);
    const FVector Aim = TargetPoint + Lead;
    return Aim + FVector(Aim.X - From.X, Aim.Y - From.Y, 0.0).GetSafeNormal() * Beyond;
}

FVector APDZombieElite::PlannedReleasePoint(const FVector& Location, const FVector& TargetLocation) const
{
    const FVector Aim = (TargetLocation - Location).GetSafeNormal2D();
    return Location + Aim * ReleaseHandOffset.X + FVector::CrossProduct(FVector::UpVector, Aim) * ReleaseHandOffset.Y +
        FVector(0.0, 0.0, ReleaseHandOffset.Z);
}

bool APDZombieElite::IsTooCloseToRaisedTarget(const AActor& Target, const FVector& Location) const
{
    // Standing on something (a crate, a narrow wall): right under it the zombie only hits the edge or barely leaves the
    // hand. Location is a body (actor) position; its feet are the capsule half height lower.
    const APawn* TargetPawn = Cast<APawn>(&Target);
    const FVector TargetFeet = TargetPawn ? TargetPawn->GetNavAgentLocation() : Target.GetActorLocation();
    const double LocationFeetZ = Location.Z - (GetActorLocation().Z - GetNavAgentLocation().Z);
    return TargetFeet.Z - LocationFeetZ >= RaisedHeight && FVector::Dist2D(TargetFeet, Location) < RaisedTargetMinThrowDistance;
}

bool APDZombieElite::CanPlanThrowFrom(const AActor& Target, const APDZombie& Donor, const FVector& Location) const
{
    return CanPlanThrowFrom(Target, *Donor.GetCapsuleComponent(), &Donor, Location);
}

bool APDZombieElite::CanPlanThrowFrom(const AActor& Target, const UCapsuleComponent& Capsule, const AActor* Donor, const FVector& Location,
    const bool bAllowHighArc) const
{
    const FVector Delta = Target.GetActorLocation() - Location;
    if (Delta.Size() < MinimumThrowRange || Delta.Size() > MaximumThrowRange || IsTooCloseToRaisedTarget(Target, Location)) return false;
    // Approximate the throwing hand before the montage has started. Release checks its actual position.
    const FVector Start = PlannedReleasePoint(Location, Target.GetActorLocation());
    FVector Velocity;
    return FindClearThrow(Start, Target, Capsule, Donor, Velocity, bAllowHighArc);
}

const UCapsuleComponent* APDZombieElite::GetDonorCapsule() const
{
    const APDZombie* Default = ThrowableZombieClass ? ThrowableZombieClass->GetDefaultObject<APDZombie>() : GetDefault<APDZombie>();
    return Default ? Default->GetCapsuleComponent() : nullptr;
}

bool APDZombieElite::IsGoodThrowSpot(const AActor& Target, const UCapsuleComponent& Capsule, const AActor* Donor, const FVector& Spot) const
{
    const double Distance = FVector::Dist2D(Spot, Target.GetActorLocation());
    return Distance >= StandoffMinDistance * 0.85f && Distance <= StandoffMaxDistance * 1.15f &&
        CanPlanThrowFrom(Target, Capsule, Donor, Spot + (GetActorLocation() - GetNavAgentLocation()));
}

bool APDZombieElite::FindThrowSpot(const AActor& Target, const UCapsuleComponent& Capsule, const AActor* Donor, FVector& OutSpot,
    const FVector* Avoid) const
{
    auto* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    const FVector Feet = GetNavAgentLocation();
    const ANavigationData* Nav = Navigation ? Navigation->GetNavDataForProps(GetNavAgentPropertiesRef(), Feet) : nullptr;
    if (!Nav) return false;
    const FVector TargetLocation = Target.GetActorLocation();
    const FVector BodyOffset = GetActorLocation() - Feet;
    // Points on rings around the target at the elite's floor height, nearest to the elite first.
    TArray<FVector> Candidates;
    for (int32 Ring = 0; Ring < SpotRings; ++Ring)
    {
        const float Radius = FMath::Lerp(StandoffMinDistance, StandoffMaxDistance, SpotRings > 1 ? Ring / float(SpotRings - 1) : 0.0f);
        for (int32 Step = 0; Step < SpotDirections; ++Step)
        {
            const FVector Direction = FRotator(0.0f, 360.0f * Step / SpotDirections, 0.0f).Vector();
            FNavLocation Point;
            if (!Navigation->ProjectPointToNavigation(FVector(TargetLocation.X, TargetLocation.Y, Feet.Z) + Direction * Radius, Point,
                FVector(60.0, 60.0, 250.0), Nav)) continue;
            const double Distance = FVector::Dist2D(Point.Location, TargetLocation);
            if (Distance < StandoffMinDistance * 0.85f || Distance > StandoffMaxDistance * 1.15f) continue;
            // Not where a throw just turned out blocked at the release.
            if (Avoid && FVector::DistSquared2D(Point.Location, *Avoid) < FMath::Square(BlockedSpotAvoidRadius)) continue;
            Candidates.Add(Point.Location);
        }
    }
    Candidates.Sort([&Feet](const FVector& A, const FVector& B) { return FVector::DistSquared2D(A, Feet) < FVector::DistSquared2D(B, Feet); });
    // Prefer a spot with a clear low arc: the steep fallback arc sends the zombie ten metres up before it comes down.
    for (const bool bAllowHighArc : { false, true })
    {
        int32 ArcChecks = 0;
        int32 PathChecks = 0;
        for (const FVector& Candidate : Candidates)
        {
            if (++ArcChecks > MaxSpotArcChecks || PathChecks >= MaxSpotPathChecks) break;
            if (!CanPlanThrowFrom(Target, Capsule, Donor, Candidate + BodyOffset, bAllowHighArc)) continue;
            ++PathChecks;
            FPathFindingQuery Query(this, *Nav, Feet, Candidate);
            Query.SetAllowPartialPaths(false);
            if (!Navigation->TestPathSync(Query)) continue;
            OutSpot = Candidate;
            return true;
        }
    }
    return false;
}

void APDZombieElite::UpdateStandoff(AActor& Target)
{
    auto* AI = GetController<APDZombieController>();
    if (!AI) return;
    const float Now = GetWorld()->GetTimeSeconds();
    if (Phase != EPDZombieElitePhase::Standoff)
    {
        // Instead of chasing to the foot of the wall (and swinging at nothing), keep the StateTree out of it and wait at
        // a distance a zombie can be thrown up from.
        CancelAttack();
        CancelTurn();
        PauseBrain();
        SetMovementPace(true);
        bHasStandoffGoal = false;
        NextStandoffPlanAt = 0.0f;
        SetPhase(EPDZombieElitePhase::Standoff);
    }
    if (Now >= NextStandoffPlanAt)
    {
        NextStandoffPlanAt = Now + StandoffReplanInterval;
        const UCapsuleComponent* Capsule = GetDonorCapsule();
        if (Capsule && !(bHasStandoffGoal && IsGoodThrowSpot(Target, *Capsule, nullptr, StandoffGoal)))
        {
            FVector Spot;
            if (FindThrowSpot(Target, *Capsule, nullptr, Spot))
            {
                StandoffGoal = Spot;
                bHasStandoffGoal = true;
                AI->MoveToLocation(Spot, SpotAcceptance, false, true, false, false, {}, false);
            }
        }
        else if (bHasStandoffGoal && AI->GetMoveStatus() == EPathFollowingStatus::Idle &&
            FVector::DistSquared2D(GetNavAgentLocation(), StandoffGoal) > FMath::Square(SpotAcceptance + 30.0f))
        {
            AI->MoveToLocation(StandoffGoal, SpotAcceptance, false, true, false, false, {}, false);
        }
    }
    // Stand facing the target while waiting.
    if (GetVelocity().SizeSquared2D() < FMath::Square(StandingSpeed))
    {
        const FVector Facing = Target.GetActorLocation() - GetActorLocation();
        SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.0f, Facing.Rotation().Yaw, 0.0f), 0.033f, StandingTurnRateDegrees));
    }
}

bool APDZombieElite::BeginCarry(AActor& Target)
{
    auto* AI = GetController<APDZombieController>();
    if (!AI || !IsValid(HeldZombie)) return false;
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    Movement->SetMovementMode(MOVE_Walking);
    Movement->MaxWalkSpeed = CarrySpeed;
    EPathFollowingRequestResult::Type Result = EPathFollowingRequestResult::Failed;
    // High target, or one standing on something it is already too close to (a narrow wall): toward a throwing spot.
    bCarryToSpot = bCarryMode || IsTooCloseToRaisedTarget(Target, GetActorLocation());
    CarryBlockedSince = 0.0f;
    if (bCarryToSpot)
    {
        // High target: toward the nearest spot a zombie can be thrown up from (it throws earlier if the arc opens on the
        // way). Already at one: walk in toward the target as far as the near standoff ring and throw on the way.
        FVector Spot;
        if (FindThrowSpot(Target, *HeldZombie->GetCapsuleComponent(), HeldZombie, Spot))
        {
            CarryGoal = Spot;
            bCarryAdvanced = false;
            FVector Advance;
            if (FVector::DistSquared2D(Spot, GetNavAgentLocation()) <= FMath::Square(CarryAdvanceSpotDistance) && FindCarryAdvance(Target, Advance))
            {
                CarryGoal = Advance;
                bCarryAdvanced = true;
            }
            Result = AI->MoveToLocation(CarryGoal, SpotAcceptance, false, true, false, false, {}, false);
        }
    }
    else
    {
        // On its own level: come after the target and throw on the way.
        CarryGoal = Target.GetActorLocation();
        Result = AI->MoveToActor(&Target, CarryChaseDistance, true, true, false, {}, false);
    }
    if (Result == EPathFollowingRequestResult::Failed)
    {
        Movement->DisableMovement();
        return false;
    }
    // The body turns to the target itself while the legs follow the path (four-way carry blend space).
    if (!bCarryRotationSaved)
    {
        bSavedOrientToMovement = Movement->bOrientRotationToMovement;
        bCarryRotationSaved = true;
    }
    Movement->bOrientRotationToMovement = false;
    const float Now = GetWorld()->GetTimeSeconds();
    CarryStartTime = Now;
    CarryStoppedAt = 0.0f;
    CarryTossFailures = 0;
    bCarryStopping = false;
    bTossFromCarry = false;
    NextCarryTossCheckAt = Now + CarryTossDelaySeconds;
    NextCarrySpotSearchAt = 0.0f;
    SetPhase(EPDZombieElitePhase::Carry);
    UE_LOG(LogPDZombieElite, Display, TEXT("%s carrying %s %s %s"), *GetName(), *GetNameSafe(HeldZombie),
        bCarryToSpot ? TEXT("to") : TEXT("after"), bCarryToSpot ? *CarryGoal.ToCompactString() : *Target.GetName());
    return true;
}

bool APDZombieElite::FindCarryAdvance(const AActor& Target, FVector& OutLocation) const
{
    // Straight in toward the target, stopping on the near standoff ring (nothing to do if already inside it).
    const FVector Feet = GetNavAgentLocation();
    const FVector TargetLocation = Target.GetActorLocation();
    if (FVector::Dist2D(Feet, TargetLocation) <= StandoffMinDistance + CarryAdvanceMinWalk) return false;
    auto* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    FNavLocation Advance;
    if (!Navigation || !Navigation->ProjectPointToNavigation(FVector(TargetLocation.X, TargetLocation.Y, Feet.Z) +
        (Feet - TargetLocation).GetSafeNormal2D() * StandoffMinDistance, Advance, FVector(60.0, 60.0, 250.0))) return false;
    OutLocation = Advance.Location;
    return true;
}

float APDZombieElite::ComputeCarryFacingYaw(const FVector& Velocity, const FVector& ToTarget, const float CurrentYaw,
    const bool bForceTarget, const float AwayDegrees)
{
    constexpr double WalkingSpeed = 50.0;
    const FVector Walk(Velocity.X, Velocity.Y, 0.0);
    const FVector Aim(ToTarget.X, ToTarget.Y, 0.0);
    const bool bWalking = Walk.SizeSquared() >= FMath::Square(WalkingSpeed);
    if (Aim.IsNearlyZero()) return bWalking ? Walk.Rotation().Yaw : CurrentYaw;
    const float AimYaw = Aim.Rotation().Yaw;
    if (bForceTarget || !bWalking) return AimYaw;
    // Walking away from the target (e.g. around a crate to a throwing spot behind it): face the way it walks.
    return FMath::Abs(FMath::FindDeltaAngleDegrees(Walk.Rotation().Yaw, AimYaw)) > AwayDegrees ? Walk.Rotation().Yaw : AimYaw;
}

void APDZombieElite::FaceWhileCarrying(const AActor& Target, const float DeltaSeconds, const bool bForceTarget)
{
    const float Yaw = ComputeCarryFacingYaw(GetVelocity(), Target.GetActorLocation() - GetActorLocation(), GetActorRotation().Yaw, bForceTarget, CarryAwayDegrees);
    SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.0f, Yaw, 0.0f), DeltaSeconds, CarryTurnRateDegrees));
}

void APDZombieElite::HandleBlockedCarryRelease(const float Now)
{
    // The arc closed at the last moment (walked behind something, or the hand was lower than planned): keep the zombie
    // and try again a little later; from a throwing spot, go to another one first; chasing, walk on after the target.
    if (++CarryTossFailures >= CarryMaxTossFailures)
    {
        CancelZombieThrow();
        return;
    }
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    if (Movement->MovementMode == MOVE_None) Movement->SetMovementMode(MOVE_Walking);
    Movement->MaxWalkSpeed = CarrySpeed;
    NextCarryTossCheckAt = Now + CarryTossRetrySeconds;
    bTossFromCarry = false;
    bCarryStopping = false;
    SetPhase(EPDZombieElitePhase::Carry);
    auto* AI = GetController<APDZombieController>();
    if (!AI || !IsValid(HeldZombie) || !ThrowTarget.IsValid()) return;
    const FVector Here = GetNavAgentLocation();
    FVector Spot;
    if (bCarryToSpot && FindThrowSpot(*ThrowTarget.Get(), *HeldZombie->GetCapsuleComponent(), HeldZombie, Spot, &Here) &&
        AI->MoveToLocation(Spot, SpotAcceptance, false, true, false, false, {}, false) != EPathFollowingRequestResult::Failed)
    {
        CarryGoal = Spot;
        bCarryAdvanced = true;
        CarryStartTime = Now;
        CarryStoppedAt = 0.0f;
        UE_LOG(LogPDZombieElite, Display, TEXT("%s release blocked: carrying %s to another spot %s"), *GetName(), *GetNameSafe(HeldZombie),
            *Spot.ToCompactString());
        return;
    }
    if (!bCarryToSpot) AI->MoveToActor(ThrowTarget.Get(), CarryChaseDistance, true, true, false, {}, false);
}

APDZombieElite::ECarryToss APDZombieElite::CheckCarryToss(const AActor& Target, const bool bAllowHighArc) const
{
    if (!IsValid(HeldZombie)) return ECarryToss::Blocked;
    // Where the hand will be at the release: on the move it keeps walking (slowed) while the toss winds up; for a standing
    // throw it first brakes to a stop (v^2 / 2a farther on).
    const FVector Velocity2D(GetVelocity().X, GetVelocity().Y, 0.0);
    const float Brake = FMath::Max(1.0f, GetCharacterMovement()->GetMaxBrakingDeceleration());
    const FVector Ahead = GetActorLocation() + (bThrowOnTheMove ? Velocity2D * (CarryTossSpeedScale * FMath::Min(ReleaseSeconds, TossSeconds))
        : Velocity2D * (Velocity2D.Size() / (2.0f * Brake)));
    // Range from the hand at the release (a standing toss lets go about a metre in front of the body).
    const FVector Start = PlannedReleasePoint(Ahead, Target.GetActorLocation());
    const double Distance = FVector::Dist(Start, Target.GetActorLocation());
    const float MaxRange = bAllowHighArc ? MaximumThrowRange : FMath::Min(MaximumThrowRange, CarryTossMaxRange);
    if (Distance > MaxRange) return ECarryToss::OutOfRange;
    // Too close (the zombie would barely leave the hand), or right under a target standing on something: counts as
    // blocked (it moves to a throwing spot).
    const float MinRange = bCarryMode ? MinimumThrowRange : FMath::Min(MinimumThrowRange, CarryCloseThrowRange);
    if (Distance < MinRange || IsTooCloseToRaisedTarget(Target, Ahead)) return ECarryToss::Blocked;
    const FVector ToTarget = Target.GetActorLocation() - GetActorLocation();
    if (FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, ToTarget.Rotation().Yaw)) > CarryTossFacingDegrees) return ECarryToss::NotFacing;
    FVector Velocity;
    // The steep angle only standing at a throwing spot.
    return FindClearThrow(Start, Target, *HeldZombie->GetCapsuleComponent(), HeldZombie, Velocity, bAllowHighArc)
        ? ECarryToss::Ready : ECarryToss::Blocked;
}

bool APDZombieElite::IsCarryingZombie() const
{
    switch (Phase)
    {
    case EPDZombieElitePhase::Pickup:
    case EPDZombieElitePhase::Hold:
    case EPDZombieElitePhase::Carry:
        return true;
    case EPDZombieElitePhase::Toss:
    case EPDZombieElitePhase::CarryToss:
        // Empty-handed from the release on: the pose under the toss turns back to the ordinary idle / walk while the toss
        // still covers the body, so its blend-out goes straight into the idle (not into the carry hold, then the idle).
        return GetPhaseElapsedSeconds() < FMath::Min(ReleaseSeconds, TossSeconds);
    default:
        return false;
    }
}

float APDZombieElite::GetPhaseElapsedSeconds() const
{
    // Server time on every machine (PhaseStartTime is the server's), like OnRep_Phase.
    const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
    const float Now = GS ? GS->GetServerWorldTimeSeconds() : (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f);
    return FMath::Max(0.0f, Now - PhaseStartTime);
}

bool APDZombieElite::IsAttemptTargetValid(const AActor* Target) const
{
    if (!bCarryMode) return CanThrowAt(Target);
    const APDCharacterBase* Victim = Cast<APDCharacterBase>(Target);
    return Victim && Victim->IsAlive() && Victim->IsPlayerControlled();
}

bool APDZombieElite::IsThrowable(const APDZombie& Other) const
{
    if (ThrowableZombieClass && Other.GetClass() != ThrowableZombieClass) return false;
    if (&Other == this || Other.IsA<APDZombieElite>() || !Other.IsAlive() || Other.GetStats().bCanThrow ||
        Other.GetZombieRole() == EPDZombieRole::Disruptor || !Other.GetCharacterMovement()->IsMovingOnGround()) return false;
    const auto* Existing = Other.FindComponentByClass<UPDZombieThrownComponent>();
    // Free, or already called over by this elite.
    return !Existing || !Existing->IsReserved() || (Existing->GetPhase() == EPDZombieThrownPhase::Summoned && Existing->GetCarrier() == this);
}

UPDZombieThrownComponent* APDZombieElite::PayloadOf(APDZombie& Other) const
{
    auto* Carry = Other.FindComponentByClass<UPDZombieThrownComponent>();
    if (!Carry)
    {
        Carry = NewObject<UPDZombieThrownComponent>(&Other);
        Other.AddInstanceComponent(Carry);
        Carry->RegisterComponent();
    }
    return Carry;
}

bool APDZombieElite::IsPayloadHeld() const
{
    const UPDZombieThrownComponent* Carry = Payload.Get();
    if (!Carry || Carry->GetCarrier() != this) return false;
    const EPDZombieThrownPhase PayloadPhase = Carry->GetPhase();
    return PayloadPhase == EPDZombieThrownPhase::Preparing || PayloadPhase == EPDZombieThrownPhase::Held;
}

void APDZombieElite::PauseBrain()
{
    auto* AI = GetController<APDZombieController>();
    if (!AI) return;
    if (UBrainComponent* Brain = AI->GetBrainComponent(); Brain && Brain->IsRunning() && !bBrainPaused)
    {
        Brain->PauseLogic(TEXT("Elite throw"));
        bBrainPaused = true;
    }
}

bool APDZombieElite::TryThrowZombie(AActor* Target)
{
    const bool bReady = Phase == EPDZombieElitePhase::Idle || Phase == EPDZombieElitePhase::Standoff;
    if (!HasAuthority() || !IsAlive() || !bReady || IsAttacking() ||
        GetWorld()->GetTimeSeconds() < NextThrowAt || !PickupAnimation || !HoldAnimation || !TossAnimation || !IsAttemptTargetValid(Target)) return false;
    const float MinDot = FMath::Cos(FMath::DegreesToRadians(GrabConeDegrees));
    APDZombie* Candidate = nullptr;
    double BestDistance = FMath::Square(GrabRadius);
    for (TActorIterator<APDZombie> It(GetWorld()); It; ++It)
    {
        APDZombie* Other = *It;
        if (!IsThrowable(*Other)) continue;
        const double Dist = FVector::DistSquared(GetActorLocation(), Other->GetActorLocation());
        if (Dist >= BestDistance) continue;
        // Only grab what is in front: the hand comes down in front early in the pickup, and a zombie behind would be
        // pulled through the elite's body.
        const FVector ToOther = (Other->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
        if (FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ToOther) < MinDot) continue;
        FCollisionQueryParams GrabParams(SCENE_QUERY_STAT(PDEliteGrab), false, this);
        GrabParams.AddIgnoredActor(Other);
        if (GetWorld()->LineTraceTestByChannel(GetActorLocation(), Other->GetActorLocation(), ECC_Visibility, GrabParams)) continue;
        Candidate = Other;
        BestDistance = Dist;
    }
    if (!Candidate) return false;
    // Not quite facing it: turn to it first (Seek turns in place with stepping legs), then pick it up.
    const float OffAngle = FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw,
        (Candidate->GetActorLocation() - GetActorLocation()).Rotation().Yaw));
    if (OffAngle > PickupStartFacingDegrees) return BeginSeek(Target, *Candidate, FMath::Sqrt(BestDistance), bCarryMode);
    return BeginPickup(Target, *Candidate);
}

bool APDZombieElite::TrySeekZombie(AActor* Target)
{
    const bool bReady = Phase == EPDZombieElitePhase::Idle || Phase == EPDZombieElitePhase::Standoff;
    if (!HasAuthority() || !IsAlive() || !bReady || IsAttacking() || SeekRadius <= 0.0f ||
        GetWorld()->GetTimeSeconds() < FMath::Max(NextThrowAt, NextSeekAt) || !PickupAnimation || !IsAttemptTargetValid(Target)) return false;
    if (!bCarryMode && IsElevatedTarget(*Target) && GetWorld()->GetTimeSeconds() < RetryPositionAfter &&
        FVector::DistSquared2D(GetActorLocation(), BlockedReleaseLocation) < FMath::Square(160.0)) return false;
    APDZombie* Candidate = nullptr;
    // For an unreachable target it also walks to zombies farther away and carries them back.
    double BestDistance = FMath::Square(bCarryMode ? FMath::Max(SeekRadius, FetchRadius) : SeekRadius);
    for (TActorIterator<APDZombie> It(GetWorld()); It; ++It)
    {
        APDZombie* Other = *It;
        if (!IsThrowable(*Other)) continue;
        // One standing up on something (already thrown onto the roof) cannot walk down to the elite.
        if (Other->GetNavAgentLocation().Z - GetNavAgentLocation().Z >= RaisedHeight) continue;
        const double Dist = FVector::DistSquared(GetActorLocation(), Other->GetActorLocation());
        if (Dist >= BestDistance) continue;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(PDEliteSeek), false, this);
        Params.AddIgnoredActor(Other);
        // Calling needs a clear line; walking over to fetch one (carry mode) goes by the navmesh.
        if (!bCarryMode && GetWorld()->LineTraceTestByChannel(GetActorLocation(), Other->GetActorLocation(), ECC_Visibility, Params)) continue;
        Candidate = Other;
        BestDistance = Dist;
    }
    if (!Candidate) return false;
    if (!bCarryMode && IsElevatedTarget(*Target) && !CanPlanThrowFrom(*Target, *Candidate, GetActorLocation())) return false;
    // High target (carry mode): the elite runs over and grabs it; the zombie carries on with what it was doing meanwhile.
    // Otherwise the called zombie stops what it is doing and walks to the elite.
    return BeginSeek(Target, *Candidate, FMath::Sqrt(BestDistance), bCarryMode);
}

bool APDZombieElite::BeginSeek(AActor* Target, APDZombie& Candidate, const double Distance, const bool bFetch)
{
    UPDZombieThrownComponent* Carry = PayloadOf(Candidate);
    if (!Carry->Summon(*this, Target, !bFetch)) return false;
    SeekGiveUpAt = GetWorld()->GetTimeSeconds() + SeekGiveUpSeconds + (bFetch ? Distance * FetchSecondsPerCm : 0.0f);
    // A new attempt: the last throw's release flag would otherwise stop CancelZombieThrow from freeing this zombie,
    // which then stood next to the elite with its AI paused (ignoring the player) until its own 8 s timeout.
    bReleased = false;
    bGrabbed = false;
    HeldZombie = &Candidate;
    Payload = Carry;
    ThrowTarget = Target;
    CancelAttack();
    CancelTurn();
    PauseBrain();
    SetMovementPace(true);
    if (!bFetch) Candidate.SetMovementPace(true);
    if (auto* AI = GetController<APDZombieController>()) AI->MoveToActor(&Candidate, GrabRadius * 0.5f, true, true, false);
    SetPhase(EPDZombieElitePhase::Seek);
    if (bFetch)
    {
        UE_LOG(LogPDZombieElite, Display, TEXT("%s goes to fetch %s"), *GetName(), *Candidate.GetName());
    }
    else
    {
        UE_LOG(LogPDZombieElite, Display, TEXT("%s called %s over"), *GetName(), *Candidate.GetName());
    }
    return true;
}

bool APDZombieElite::BeginPickup(AActor* Target, APDZombie& Candidate)
{
    // In carry mode it may pick up where it cannot throw from (under the wall) and carry the zombie to a spot.
    if (!bCarryMode && IsElevatedTarget(*Target) &&
        ((GetWorld()->GetTimeSeconds() < RetryPositionAfter && FVector::DistSquared2D(GetActorLocation(), BlockedReleaseLocation) < FMath::Square(160.0)) ||
            !CanPlanThrowFrom(*Target, Candidate, GetActorLocation()))) return false;
    UPDZombieThrownComponent* Carry = PayloadOf(Candidate);
    if (!Carry->Reserve(*this, Target)) return false;
    HeldZombie = &Candidate;
    Payload = Carry;
    ThrowTarget = Target;
    const EMovementMode CurrentMode = GetCharacterMovement()->MovementMode.GetValue();
    SavedMovementMode = CurrentMode == MOVE_None ? MOVE_Walking : CurrentMode;
    CancelAttack();
    CancelTurn();
    if (auto* AI = GetController<APDZombieController>()) AI->StopMovement();
    PauseBrain();
    GetCharacterMovement()->StopMovementImmediately();
    GetCharacterMovement()->DisableMovement();
    bReleased = false;
    bGrabbed = false;
    SetPhase(EPDZombieElitePhase::Pickup);
    UE_LOG(LogPDZombieElite, Display, TEXT("%s reserved %s"), *GetName(), *Candidate.GetName());
    return true;
}

void APDZombieElite::SetPhase(EPDZombieElitePhase NewPhase)
{
    Phase = NewPhase;
    PhaseStartTime = GetWorld()->GetTimeSeconds();
    OnRep_Phase();
    ForceNetUpdate();
}

void APDZombieElite::OnRep_Phase()
{
    if (GetNetMode() == NM_DedicatedServer && Phase == EPDZombieElitePhase::Idle) return;
    UAnimInstance* Instance = GetMesh()->GetAnimInstance();
    if (!Instance) return;
    if (Phase == EPDZombieElitePhase::Carry)
    {
        // The carry walk itself is the ABP's carry blend space (IsCarryingZombie): let the pickup (or a toss that could
        // not let go) blend into it.
        StopPhaseMontages(*Instance, 0.25f);
        return;
    }
    UAnimSequence* Animation = nullptr;
    float Seconds = 1.0f;
    FName Slot = TEXT("DefaultSlot");
    switch (Phase)
    {
    case EPDZombieElitePhase::Pickup: Animation = PickupAnimation; Seconds = PickupSeconds; break;
    case EPDZombieElitePhase::Hold: Animation = HoldAnimation; Seconds = HoldSeconds; break;
    case EPDZombieElitePhase::Toss: Animation = TossAnimation; Seconds = TossSeconds; break;
    // Throwing while it walks: the toss on the upper body, the legs stay on the carry blend space.
    case EPDZombieElitePhase::CarryToss: Animation = TossAnimation; Seconds = TossSeconds; Slot = TEXT("UpperBody"); break;
    // After a standing toss: its own blend-out (started before the end) carries it into the idle; cutting it here
    // snapped the follow-through to the base pose in 0.2 s.
    case EPDZombieElitePhase::Recovery: return;
    // Only its own clips: on a client the resumed StateTree may already have started an attack or a turn montage.
    default:
        StopPhaseMontages(*Instance, 0.2f);
        return;
    }
    if (!Animation) return;
    // Keep the hold loop at authored speed. Pickup and toss match the server phase durations.
    const float Rate = Phase == EPDZombieElitePhase::Hold ? 1.0f : Animation->GetPlayLength() / FMath::Max(0.05f, Seconds);
    const float Position = GetPhaseElapsedSeconds() * Rate;
    // Blend out only after the clip has fully played (trigger 0): the default early blend-out left ~0.3 s between
    // pickup and hold where the arms dropped to the base pose (and the carried zombie dipped with the hand). The
    // standing toss is the exception: it eases out over its follow-through into the idle (TossBlendOutSeconds).
    const bool bStandingToss = Phase == EPDZombieElitePhase::Toss;
    const float BlendOut = bStandingToss ? TossBlendOutSeconds : 0.2f;
    const float BlendOutTrigger = bStandingToss ? TossBlendOutSeconds : 0.0f;
    if (Position >= Animation->GetPlayLength()) return;
    if (UAnimMontage* Montage = Instance->PlaySlotAnimationAsDynamicMontage(Animation, Slot, 0.18f, BlendOut, Rate, 1, BlendOutTrigger, Position))
    {
        PhaseMontages.RemoveAll([](const TWeakObjectPtr<UAnimMontage>& Entry) { return !Entry.IsValid(); });
        PhaseMontages.Add(Montage);
    }
}

void APDZombieElite::StopPhaseMontages(UAnimInstance& Instance, const float BlendOutSeconds)
{
    // Montage_Stop leaves a montage that already finished or is blending out alone.
    for (const TWeakObjectPtr<UAnimMontage>& Montage : PhaseMontages)
    {
        if (Montage.IsValid()) Instance.Montage_Stop(BlendOutSeconds, Montage.Get());
    }
    PhaseMontages.Reset();
}

bool APDZombieElite::ReleaseZombie()
{
    // Never move a zombie that is no longer in this hand (UpdateAbility ends the attempt then).
    if (!Payload.IsValid() || !IsValid(HeldZombie) || !ThrowTarget.IsValid() || !IsPayloadHeld()) return false;
    // Evaluate this frame on the server so the attached character leaves the actual palm.
    GetMesh()->TickAnimation(0.0f, false);
    GetMesh()->RefreshBoneTransforms();
    const FVector Start = GetMesh()->GetSocketLocation(TEXT("hand_r"));
    // Hand position at the release relative to the body (forward toward the target, right, up): what ReleaseHandOffset
    // should be for the throw planning to match the release.
    const FVector Aim = (ThrowTarget->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
    const FVector Hand = Start - GetActorLocation();
    const FVector HandOffset(FVector::DotProduct(Hand, Aim), FVector::DotProduct(Hand, FVector::CrossProduct(FVector::UpVector, Aim)), Hand.Z);
    FVector Velocity;
    if (!FindClearThrow(Start, *ThrowTarget.Get(), *HeldZombie, Velocity))
    {
        if (IsElevatedTarget(*ThrowTarget.Get()))
        {
            BlockedReleaseLocation = GetActorLocation();
            RetryPositionAfter = GetWorld()->GetTimeSeconds() + 4.0f;
        }
        UE_LOG(LogPDZombieElite, Display, TEXT("%s cancelled throw because the flight path is blocked (hand %s)"), *GetName(), *HandOffset.ToCompactString());
        return false;
    }
    UE_LOG(LogPDZombieElite, Verbose, TEXT("%s release hand %s"), *GetName(), *HandOffset.ToCompactString());
    HeldZombie->SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
    const bool bLaunched = Payload->Launch(Velocity, ZombieImpactDamage, GetStats().AttackPenetration, ThrowTarget.Get(), ThrownLandingSelfDamage);
    const float Gravity = -GetCharacterMovement()->GetGravityZ();
    UE_LOG(LogPDZombieElite, Display, TEXT("%s launched %s success=%d angle=%.0f speed=%.0f apex=+%.0f distance=%.0f target_speed=%.0f"),
        *GetName(), *GetNameSafe(HeldZombie), bLaunched, FMath::RadiansToDegrees(FMath::Atan2(Velocity.Z, Velocity.Size2D())), Velocity.Size(),
        Velocity.Z > 0.0 ? FMath::Square(Velocity.Z) / (2.0f * Gravity) : 0.0f, FVector::Dist2D(Start, ThrowTarget->GetActorLocation()),
        ThrowTarget->GetVelocity().Size2D());
    return bLaunched;
}

void APDZombieElite::UpdateAbility()
{
    const float Now = GetWorld()->GetTimeSeconds();
    const float Delta = FMath::Clamp(Now - LastUpdateTime, 0.0f, 0.1f);
    LastUpdateTime = Now;
    if (!IsAlive()) { CancelZombieThrow(); return; }
    if (Phase == EPDZombieElitePhase::Idle || Phase == EPDZombieElitePhase::Standoff)
    {
        auto* AI = GetController<APDZombieController>();
        AActor* Target = AI ? AI->GetTarget() : nullptr;
        // The target it knows of stands on something its melee cannot reach from the ground (even a low crate once the
        // player steps back from the edge): instead of staring up at it, keep to throwing distance, run to a normal
        // zombie, grab it, carry it to a spot it can be thrown from, and throw it. Near the edge it melees as usual.
        bool bHighTarget = Target && (IsMeleeBlockedTarget(*Target) | UpdateMeleeStall(*Target, Delta));
        if (Phase == EPDZombieElitePhase::MeleeApproach) return;
        if (bHighTarget)
        {
            LastElevatedTarget = Target;
            ElevatedTargetMemoryUntil = Now + ElevatedTargetMemorySeconds;
        }
        else if (!Target && Now < ElevatedTargetMemoryUntil && LastElevatedTarget.IsValid())
        {
            // Lost sight of it up there (e.g. behind the roof edge): keep throwing for a few seconds.
            Target = LastElevatedTarget.Get();
            bHighTarget = true;
        }
        if (Phase == EPDZombieElitePhase::Standoff && !bHighTarget)
        {
            CancelZombieThrow();
            return;
        }
        if (Now < NextThrowAt)
        {
            if (bHighTarget) UpdateStandoff(*Target);
            return;
        }
        // Limit the world search to three times a second when no donor is available.
        NextThrowAt = Now + 0.33f;
        if (!AI) return;
        NextThrowAt = Now;
        bCarryMode = bHighTarget;
        if (bHighTarget)
        {
            // In front: grab now. Otherwise run over to the nearest one and grab it. Then carry it to a spot.
            if (TryThrowZombie(Target) || TrySeekZombie(Target)) return;
            bCarryMode = false;
            NextThrowAt = Now + 0.33f;
            UpdateStandoff(*Target);
            return;
        }
        // A zombie within reach in front is taken right away; otherwise one nearby is called over.
        if (!TryThrowZombie(Target) && !TrySeekZombie(Target)) NextThrowAt = Now + 0.33f;
        return;
    }
    if (Phase == EPDZombieElitePhase::MeleeApproach)
    {
        // At the spot (or the walk ended / took too long): hand back to the StateTree, which now starts the swing.
        auto* AI = GetController<APDZombieController>();
        const bool bArrived = FVector::DistSquared2D(GetNavAgentLocation(), MeleeClosest) <= FMath::Square(MeleeApproachAcceptance + 15.0f);
        if (bArrived || !AI || AI->GetMoveStatus() == EPathFollowingStatus::Idle || Now - PhaseStartTime >= MeleeApproachTimeout)
            CancelZombieThrow();
        return;
    }
    if (Phase == EPDZombieElitePhase::Seek)
    {
        UPDZombieThrownComponent* Carry = Payload.Get();
        // Still called by this elite (it may have timed out and been called by another one meanwhile).
        const bool bStillValid = IsValid(HeldZombie) && HeldZombie->IsAlive() && Carry &&
            Carry->GetPhase() == EPDZombieThrownPhase::Summoned && Carry->GetCarrier() == this && IsAttemptTargetValid(ThrowTarget.Get());
        if (!bStillValid || Now > SeekGiveUpAt) { CancelZombieThrow(); return; }
        const FVector ToDonor = HeldZombie->GetActorLocation() - GetActorLocation();
        // Ease down to a walk on the last stretch so the pickup does not start from a run (it stops dead for the pickup).
        if (ToDonor.Size2D() < GrabRadius + FetchSlowDownDistance)
            GetCharacterMovement()->MaxWalkSpeed = FMath::Min(GetCharacterMovement()->MaxWalkSpeed, FetchApproachSpeed);
        if (ToDonor.Size2D() > GrabRadius) return;
        // Close enough: turn to it (the legs step in place while it turns), then start the pickup nearly facing it.
        const float Yaw = ToDonor.Rotation().Yaw;
        SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.0f, Yaw, 0.0f), Delta, PickupTurnRateDegrees));
        if (FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, Yaw)) > PickupStartFacingDegrees) return;
        if (!BeginPickup(ThrowTarget.Get(), *HeldZombie)) CancelZombieThrow();
        return;
    }
    // Zombie reserved / in hand (pickup to release): confirm the hold on every update. If it got away by itself (dropped,
    // freed, taken by another elite), end the attempt without releasing it: it is not ours any more (a release would cut
    // its fall and get-up short, or free another elite's zombie).
    const bool bShouldHold = !bReleased && (Phase == EPDZombieElitePhase::Pickup || Phase == EPDZombieElitePhase::Hold ||
        Phase == EPDZombieElitePhase::Carry || Phase == EPDZombieElitePhase::CarryToss || Phase == EPDZombieElitePhase::Toss);
    if (bShouldHold)
    {
        if (!IsPayloadHeld())
        {
            UE_LOG(LogPDZombieElite, Display, TEXT("%s lost hold of %s"), *GetName(), *GetNameSafe(HeldZombie));
            Payload.Reset();
            CancelZombieThrow();
            return;
        }
        Payload->KeepHeldBy(*this);
    }
    const APDCharacterBase* Target = Cast<APDCharacterBase>(ThrowTarget.Get());
    if (!Target || !Target->IsAlive() || (!bReleased && (!IsValid(HeldZombie) || !HeldZombie->IsAlive())))
    {
        CancelZombieThrow();
        return;
    }
    FVector Facing = Target->GetActorLocation() - GetActorLocation();
    // Face the zombie until it is in the hand (it then hangs from the hand, so facing it would spin the elite).
    if (Phase == EPDZombieElitePhase::Pickup && !bGrabbed && IsValid(HeldZombie)) Facing = HeldZombie->GetActorLocation() - GetActorLocation();
    // While carrying, FaceWhileCarrying turns the body (faster, and with the walk when heading away). Once the zombie is in
    // hand during the pickup it does not turn: the pickup clip plants the feet (they slid round); the carry walk turns it.
    const bool bPickupHolding = Phase == EPDZombieElitePhase::Pickup && bGrabbed;
    if (Phase != EPDZombieElitePhase::Carry && Phase != EPDZombieElitePhase::CarryToss && !bPickupHolding)
        SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.0f, Facing.Rotation().Yaw, 0.0f), Delta, StandingTurnRateDegrees));
    const float Elapsed = Now - PhaseStartTime;
    switch (Phase)
    {
    case EPDZombieElitePhase::Pickup:
        if (!bGrabbed && Elapsed >= FMath::Min(GrabSeconds, PickupSeconds))
        {
            if (!Payload.IsValid() || !Payload->Hold()) { CancelZombieThrow(); return; }
            bGrabbed = true;
        }
        if (Elapsed >= PickupSeconds)
        {
            // Walk on with it (after the target, or for a high target toward a throwing spot) and throw on the way.
            // Nowhere to walk: throw from here if any arc is clear.
            if (!IsValid(HeldZombie)) { CancelZombieThrow(); return; }
            if (BeginCarry(*ThrowTarget.Get())) return;
            if (!CanPlanThrowFrom(*Target, *HeldZombie, GetActorLocation()))
            {
                CancelZombieThrow();
                return;
            }
            SetPhase(EPDZombieElitePhase::Hold);
        }
        break;
    case EPDZombieElitePhase::Carry:
    {
        auto* AI = GetController<APDZombieController>();
        if (bCarryStopping)
        {
            // Stopping to throw standing: brake, keep turning to the target, then throw from where it stands.
            FaceWhileCarrying(*Target, Delta, true);
            const bool bStopped = GetVelocity().SizeSquared2D() < FMath::Square(StandingSpeed * 2.0f) || Now - CarryStoppingSince >= CarryStopSeconds;
            if (!bStopped) break;
            const ECarryToss Check = CheckCarryToss(*Target, bCarryToSpot && CarryStoppedAt > 0.0f);
            if (Check == ECarryToss::NotFacing && Now - CarryStoppingSince < CarryStopSeconds + HoldFaceExtraSeconds) break;
            bCarryStopping = false;
            if (Check == ECarryToss::Ready)
            {
                GetCharacterMovement()->StopMovementImmediately();
                GetCharacterMovement()->DisableMovement();
                bTossFromCarry = true;
                SetPhase(EPDZombieElitePhase::Toss);
                break;
            }
            // Not from here after all (the target moved, or the arc closed where it stopped): walk on with it.
            NextCarryTossCheckAt = Now + CarryTossRetrySeconds;
            if (AI && CarryStoppedAt <= 0.0f)
            {
                if (bCarryToSpot) AI->MoveToLocation(CarryGoal, SpotAcceptance, false, true, false, false, {}, false);
                else AI->MoveToActor(ThrowTarget.Get(), CarryChaseDistance, true, true, false, {}, false);
            }
            break;
        }
        // Close to a throwing spot it keeps facing the target (stepping sideways or back on the carry blend space) so a
        // throw can start before it gets there.
        const bool bNearSpot = bCarryToSpot && FVector::DistSquared2D(GetNavAgentLocation(), CarryGoal) < FMath::Square(CarryFaceTargetDistance);
        FaceWhileCarrying(*Target, Delta, bNearSpot);
        if (Now >= NextCarryTossCheckAt)
        {
            NextCarryTossCheckAt = Now + CarryTossCheckInterval;
            const ECarryToss Check = CheckCarryToss(*Target, bCarryToSpot && CarryStoppedAt > 0.0f);
            if (Check == ECarryToss::Ready)
            {
                if (bThrowOnTheMove)
                {
                    GetCharacterMovement()->MaxWalkSpeed = CarrySpeed * CarryTossSpeedScale;
                    SetPhase(EPDZombieElitePhase::CarryToss);
                    break;
                }
                // Stop first, then the standing full-body toss (the toss on the move looked unsteady).
                if (AI) AI->StopMovement();
                bCarryStopping = true;
                CarryStoppingSince = Now;
                break;
            }
            // Close enough to throw but a wall is in the way (or it is right under a target on something): after a moment
            // walk to a spot the zombie can be thrown from instead of pressing on.
            if (Check == ECarryToss::Blocked) { if (CarryBlockedSince <= 0.0f) CarryBlockedSince = Now; }
            else if (Check == ECarryToss::OutOfRange) CarryBlockedSince = 0.0f;
            FVector Spot;
            if (!bCarryToSpot && CarryBlockedSince > 0.0f && Now - CarryBlockedSince >= CarryBlockedRepositionSeconds && AI &&
                Now >= NextCarrySpotSearchAt)
            {
                if (FindThrowSpot(*ThrowTarget.Get(), *HeldZombie->GetCapsuleComponent(), HeldZombie, Spot) &&
                    AI->MoveToLocation(Spot, SpotAcceptance, false, true, false, false, {}, false) != EPathFollowingRequestResult::Failed)
                {
                    bCarryToSpot = true;
                    bCarryAdvanced = true;  // no walking back in toward the target from there
                    CarryGoal = Spot;
                    CarryStartTime = Now;
                    CarryStoppedAt = 0.0f;
                    CarryBlockedSince = 0.0f;
                    UE_LOG(LogPDZombieElite, Display, TEXT("%s throw at %s blocked: carrying %s to %s"), *GetName(), *Target->GetName(),
                        *GetNameSafe(HeldZombie), *Spot.ToCompactString());
                    break;
                }
                // Nowhere found: not again on every toss check (the search sweeps arcs and paths around the target).
                NextCarrySpotSearchAt = Now + CarrySpotRetrySeconds;
            }
        }
        const float Carried = Now - CarryStartTime;
        if (!bCarryToSpot)
        {
            // Following a target on its own level: walk after it again if it got away from where the last move ended.
            if (AI && AI->GetMoveStatus() == EPathFollowingStatus::Idle &&
                FVector::DistSquared2D(GetActorLocation(), Target->GetActorLocation()) > FMath::Square(CarryChaseDistance + 150.0f))
                AI->MoveToActor(ThrowTarget.Get(), CarryChaseDistance, true, true, false, {}, false);
            if (Carried < CarryTimeout) break;
            UE_LOG(LogPDZombieElite, Display, TEXT("%s dropped %s (no throw while following %s)"), *GetName(), *GetNameSafe(HeldZombie), *Target->GetName());
            CancelZombieThrow();
            return;
        }
        const bool bArrived = FVector::DistSquared2D(GetNavAgentLocation(), CarryGoal) <= FMath::Square(SpotAcceptance + 10.0f);
        const bool bMoveEnded = !AI || AI->GetMoveStatus() == EPathFollowingStatus::Idle;
        if (CarryStoppedAt <= 0.0f && (bArrived || bMoveEnded) && !bCarryAdvanced && Carried < CarryTimeout && AI)
        {
            // At the spot without having thrown yet: keep walking in toward the target and throw on the way.
            bCarryAdvanced = true;
            FVector Advance;
            if (FindCarryAdvance(*Target, Advance) &&
                AI->MoveToLocation(Advance, SpotAcceptance, false, true, false, false, {}, false) != EPathFollowingRequestResult::Failed)
            {
                CarryGoal = Advance;
                break;
            }
        }
        if (CarryStoppedAt <= 0.0f && (bArrived || bMoveEnded || Carried >= CarryTimeout))
        {
            // At the spot (or out of time): stand holding it, turning to the target; the check above throws from here
            // (the steep arc allowed now) once it faces it.
            if (AI) AI->StopMovement();
            CarryStoppedAt = Now;
        }
        if (CarryStoppedAt <= 0.0f || Now - CarryStoppedAt < CarryStandSeconds) break;
        UE_LOG(LogPDZombieElite, Display, TEXT("%s dropped %s (no throw from where the carry ended)"), *GetName(), *GetNameSafe(HeldZombie));
        CancelZombieThrow();
        return;
    }
    case EPDZombieElitePhase::CarryToss:
        FaceWhileCarrying(*Target, Delta, true);
        if (!bReleased && Elapsed >= FMath::Min(ReleaseSeconds, TossSeconds))
        {
            bReleased = ReleaseZombie();
            if (!bReleased)
            {
                HandleBlockedCarryRelease(Now);
                return;
            }
        }
        // Thrown: straight back to the chase / the next zombie; the toss finishes on the upper body meanwhile.
        if (Elapsed >= TossSeconds) CancelZombieThrow();
        break;
    case EPDZombieElitePhase::Hold:
    {
        // After a carry the body still has to turn to the target: hold until it faces it (a second longer at most).
        const float FacingError = FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, Facing.Rotation().Yaw));
        if (Elapsed >= HoldSeconds && (!bCarryMode || FacingError <= HoldFaceToleranceDegrees || Elapsed >= HoldSeconds + HoldFaceExtraSeconds))
            SetPhase(EPDZombieElitePhase::Toss);
        break;
    }
    case EPDZombieElitePhase::Toss:
        if (!bReleased && Elapsed >= FMath::Min(ReleaseSeconds, TossSeconds))
        {
            bReleased = ReleaseZombie();
            if (!bReleased)
            {
                // Stopped from a carry to throw: keep the zombie and walk on with it (another spot) instead of dropping it.
                if (bTossFromCarry) HandleBlockedCarryRelease(Now);
                else CancelZombieThrow();
                return;
            }
        }
        if (Elapsed >= TossSeconds) SetPhase(EPDZombieElitePhase::Recovery);
        break;
    case EPDZombieElitePhase::Recovery:
        if (Elapsed >= RecoverySeconds) CancelZombieThrow();
        break;
    default: break;
    }
}

void APDZombieElite::CancelZombieThrow()
{
    if (!HasAuthority() || Phase == EPDZombieElitePhase::Idle) return;
    const bool bWasSeeking = Phase == EPDZombieElitePhase::Seek;
    const bool bWasStandoff = Phase == EPDZombieElitePhase::Standoff;
    const bool bWasCarrying = Phase == EPDZombieElitePhase::Carry || Phase == EPDZombieElitePhase::CarryToss;
    const bool bWasApproaching = Phase == EPDZombieElitePhase::MeleeApproach;
    const bool bWasHighTarget = bCarryMode;
    bCarryToSpot = false;
    bCarryStopping = false;
    bTossFromCarry = false;
    if (Payload.IsValid() && !bReleased) Payload->Release(this);
    if (IsAlive())
    {
        // Only the pickup turns movement off; seeking walks with normal movement.
        if (GetCharacterMovement()->MovementMode == MOVE_None)
            GetCharacterMovement()->SetMovementMode(SavedMovementMode != MOVE_None ? static_cast<EMovementMode>(SavedMovementMode) : MOVE_Walking);
        // The carry walk speed is set directly; give the normal pace back (the AI sets it again from its next decision).
        if (bCarryMode || bWasCarrying) SetMovementPace(true);
        if (bCarryRotationSaved) GetCharacterMovement()->bOrientRotationToMovement = bSavedOrientToMovement;
        if (auto* AI = GetController<APDZombieController>())
        {
            if (bWasSeeking || bWasStandoff || bWasCarrying || bWasApproaching) AI->StopMovement();
            if (auto* Brain = AI->GetBrainComponent(); Brain && bBrainPaused) Brain->ResumeLogic(TEXT("Elite throw finished"));
        }
    }
    bBrainPaused = false;
    bCarryMode = false;
    bCarryRotationSaved = false;
    bHasStandoffGoal = false;
    HeldZombie = nullptr;
    Payload.Reset();
    ThrowTarget.Reset();
    // A seek that never reached the zombie only waits a little before calling another; a pickup uses the full cooldown.
    // Leaving the standoff (target came down / was lost) does not touch the cooldown. A target up where melee cannot reach
    // gets the short wait: the throws are all the elite can do against it (standing there staring was the complaint).
    const float Now = GetWorld()->GetTimeSeconds();
    if (bWasSeeking) NextSeekAt = Now + SeekCooldown;
    else if (!bWasStandoff && !bWasApproaching)
        NextThrowAt = Now + (!bReleased && Now < RetryPositionAfter ? 0.33f : bWasHighTarget ? HighTargetThrowCooldown : ThrowCooldown);
    SetPhase(EPDZombieElitePhase::Idle);
}

void APDZombieElite::HandleEliteDeath(APDZombie* Zombie) { CancelZombieThrow(); }

float APDZombieElite::GetThrownRecoverySeconds() const
{
    const float GetUp = ThrownGetUpAnimation ? ThrownGetUpAnimation->GetPlayLength() / FMath::Max(0.1f, ThrownGetUpPlayRate) : 0.65f;
    return ThrownSettleSeconds + ThrownGetUpBlendSeconds + GetUp;
}

void APDZombieElite::EndPlay(const EEndPlayReason::Type Reason)
{
    PartyHealth.Unbind();
    if (HasAuthority()) CancelZombieThrow();
    GetWorldTimerManager().ClearTimer(AbilityTimer);
    Super::EndPlay(Reason);
}

void APDZombieElite::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(APDZombieElite, Phase);
    DOREPLIFETIME(APDZombieElite, HeldZombie);
    DOREPLIFETIME(APDZombieElite, PhaseStartTime);
}
