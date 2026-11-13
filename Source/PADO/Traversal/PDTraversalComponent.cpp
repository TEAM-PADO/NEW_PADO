#include "Traversal/PDTraversalComponent.h"
#include "Traversal/PDTraversalDefinition.h"
#include "Traversal/PDTraversalWindow.h"
#include "Traversal/PDGA_Traversal.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/BoxComponent.h"
#include "EngineUtils.h"
#include "Engine/OverlapResult.h"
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

namespace PDTraversalGeometry
{
bool IsValidSpaceProfile(const UPDTraversalDefinition* Profile)
{
    return Profile && FMath::IsFinite(Profile->Reach) && Profile->Reach > 0
        && FMath::IsFinite(Profile->ProbeRadius) && Profile->ProbeRadius > 0
        && FMath::IsFinite(Profile->MaxDrop) && Profile->MaxDrop > 0
        && FMath::IsFinite(Profile->Clearance) && Profile->Clearance >= 0;
}

bool IsValidProfile(const UPDTraversalDefinition* Profile)
{
    return IsValidSpaceProfile(Profile) && FMath::IsFinite(Profile->MinHeight) && Profile->MinHeight > 0
        && FMath::IsFinite(Profile->MaxHeight) && Profile->MaxHeight >= Profile->MinHeight
        && FMath::IsFinite(Profile->MaxDepth) && Profile->MaxDepth > 0;
}

bool IsStationaryObstacle(const UPrimitiveComponent* Component)
{
    return IsValid(Component) && !Component->IsSimulatingPhysics() && Component->GetComponentVelocity().IsNearlyZero();
}

// Both detected and authored ledges use the same entry, crossing and standing-exit checks.
bool CheckClearance(UWorld* World, const ACharacter* Character, const UPDTraversalDefinition* Profile,
    const FVector& Feet, float Radius, float HalfHeight, float ClearanceHalfHeight,
    FPDTraversalState& Candidate, const TCHAR*& Failure)
{
    auto Reject = [&](const TCHAR* Reason) { Failure = Reason; return false; };
    const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
    const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
    const FVector Forward = -Candidate.FrontNormal;
    const bool bFolded = ClearanceHalfHeight < HalfHeight;
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, HalfHeight);
    const FCollisionShape ClearanceShape = FCollisionShape::MakeCapsule(Radius, ClearanceHalfHeight);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PDTraversalClearance), false, Character);
    const FCollisionResponseParams Responses(Capsule->GetCollisionResponseToChannels());
    FCollisionQueryParams RuntimeQuery = Query;
    if (bFolded)
    {
        RuntimeQuery.AddIgnoredComponent(Candidate.Obstacle.Get());
        for (const auto& Frame : Candidate.WindowFrameComponents) RuntimeQuery.AddIgnoredComponent(Frame.Get());
    }
    const FVector FrontRoom = Candidate.FrontLedge - Forward * (Radius + Profile->Clearance)
        + FVector(0,0,ClearanceHalfHeight + Profile->Clearance);
    FHitResult RoomHit;
    auto HasEntryRoom = [&](float CheckHalfHeight, const FCollisionQueryParams& EntryQuery)
    {
        const FCollisionShape EntryShape = FCollisionShape::MakeCapsule(Radius, CheckHalfHeight);
        const FVector EntryStart = Feet + FVector(0,0,CheckHalfHeight);
        const FVector EntryEnd = Candidate.FrontLedge - Forward * (Radius + Profile->Clearance)
            + FVector(0,0,CheckHalfHeight + Profile->Clearance);
        const FVector RaisedStart(EntryStart.X, EntryStart.Y, EntryEnd.Z);
        return !World->SweepSingleByChannel(RoomHit, EntryStart, RaisedStart, FQuat::Identity,
            Capsule->GetCollisionObjectType(), EntryShape, EntryQuery, Responses)
            && !World->SweepSingleByChannel(RoomHit, RaisedStart, EntryEnd, FQuat::Identity,
                Capsule->GetCollisionObjectType(), EntryShape, EntryQuery, Responses);
    };
    if (!HasEntryRoom(ClearanceHalfHeight, Query) || (bFolded && !HasEntryRoom(HalfHeight, RuntimeQuery)))
        return Reject(TEXT("front-room"));

    Candidate.bHasBackFloor = false;
    if (Candidate.bHasBackLedge)
    {
        const FVector BackRoom = Candidate.BackLedge + Forward * (Radius + Profile->Clearance)
            + FVector(0,0,ClearanceHalfHeight + Profile->Clearance);
        bool bCrossingClear = !World->SweepSingleByChannel(RoomHit, FrontRoom, BackRoom, FQuat::Identity,
            Capsule->GetCollisionObjectType(), ClearanceShape, Query, Responses);
        if (bCrossingClear && bFolded)
        {
            const FVector StandingOffset(0,0,HalfHeight - ClearanceHalfHeight);
            bCrossingClear = !World->SweepSingleByChannel(RoomHit, FrontRoom + StandingOffset, BackRoom + StandingOffset,
                FQuat::Identity, Capsule->GetCollisionObjectType(), Shape, RuntimeQuery, Responses);
        }
        if (bCrossingClear)
        {
            FVector FloorStart = BackRoom;
            if (Candidate.Window && Candidate.Window->bOverrideLanding)
            {
                FloorStart = Candidate.Window->GetLandingTarget(Forward);
                FloorStart.Z += Profile->ProbeRadius * 2;
            }
            FHitResult Floor;
            if (World->LineTraceSingleByChannel(Floor, FloorStart,
                FloorStart - FVector(0,0,ClearanceHalfHeight + Profile->MaxDrop), Profile->TraceChannel, Query)
                && Movement->IsWalkable(Floor) && (Candidate.bExplicitWindow
                    || FMath::Abs(Floor.ImpactPoint.Z - Candidate.BackLedge.Z) <= Profile->MaxDrop))
            {
                const FVector FloorCenter = Floor.ImpactPoint + FVector(0,0,HalfHeight + Profile->Clearance);
                if (!World->OverlapBlockingTestByChannel(FloorCenter, FQuat::Identity,
                    Capsule->GetCollisionObjectType(), Shape, Query, Responses)
                    && (!Candidate.bExplicitWindow || UPDTraversalComponent::HasWindowLandingRoom(
                        Character, Profile, Candidate, Floor.ImpactPoint, Radius, HalfHeight)))
                {
                    Candidate.bHasBackFloor = true;
                    Candidate.BackFloor = Floor.ImpactPoint;
                    Candidate.BackHeight = FMath::Abs(Candidate.BackLedge.Z - Candidate.BackFloor.Z);
                }
            }
        }
        else
        {
            Candidate.bHasBackLedge = false;
            Candidate.Depth = FMath::Max(0.f, float(FVector::Dist2D(Candidate.FrontLedge, RoomHit.ImpactPoint)));
        }
    }

    const FVector TopRoom = Candidate.FrontLedge + Forward * (Radius + Profile->Clearance)
        + FVector(0,0,ClearanceHalfHeight + Profile->Clearance);
    if (World->OverlapBlockingTestByChannel(TopRoom, FQuat::Identity,
        Capsule->GetCollisionObjectType(), ClearanceShape, Query, Responses)) return Reject(TEXT("top-room"));
    if (bFolded)
    {
        if (!Candidate.bHasBackLedge || !Candidate.bHasBackFloor) return Reject(TEXT("folded-exit"));
        if (World->OverlapBlockingTestByChannel(TopRoom + FVector(0,0,HalfHeight - ClearanceHalfHeight), FQuat::Identity,
            Capsule->GetCollisionObjectType(), Shape, RuntimeQuery, Responses)) return Reject(TEXT("top-room"));
    }
    if (Candidate.bExplicitWindow && (!Candidate.bHasBackLedge || !Candidate.bHasBackFloor))
        return Reject(TEXT("window-exit"));
    Candidate.bUsesFoldedClearance = bFolded;
    return true;
}
}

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

bool UPDTraversalComponent::HasWindowLandingRoom(const ACharacter* Character, const UPDTraversalDefinition* Profile,
    const FPDTraversalState& Plan, const FVector& Landing, float Radius, float HalfHeight)
{
    if (!IsValid(Plan.Window)) return false;
    const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PDTraversalWindowExit), false, Character);
    Query.AddIgnoredComponent(Plan.Obstacle.Get());
    for (const auto& Frame : Plan.WindowFrameComponents) Query.AddIgnoredComponent(Frame.Get());
    const FVector ExitCenter = Plan.BackLedge - Plan.FrontNormal * (Radius + Profile->Clearance)
        + FVector(0,0,HalfHeight + Profile->Clearance);
    const FVector LandingCenter = Landing + FVector(0,0,HalfHeight + Profile->Clearance);
    FHitResult Hit;
    return !Plan.Window->GetWorld()->SweepSingleByChannel(Hit, ExitCenter, LandingCenter, FQuat::Identity,
        Capsule->GetCollisionObjectType(), FCollisionShape::MakeCapsule(Radius, HalfHeight), Query,
        FCollisionResponseParams(Capsule->GetCollisionResponseToChannels()));
}

bool UPDTraversalComponent::BuildWindowPlan(const APDTraversalWindow* Window, const ACharacter* Character,
    const UPDTraversalDefinition* Profile, const FVector& Feet, const FVector& Direction,
    float Radius, float HalfHeight, FPDTraversalState& Plan, const TCHAR*& Failure)
{
    using namespace PDTraversalGeometry;
    auto Reject = [&](const TCHAR* Reason) { Failure = Reason; return false; };
    if (!IsValid(Window) || !Character || !IsValidSpaceProfile(Profile) || !Window->HasValidOpening()
        || !Window->GetWorld() || !Character->GetCapsuleComponent() || !Character->GetCharacterMovement()
        || Feet.ContainsNaN() || Direction.ContainsNaN()
        || !FMath::IsFinite(Radius) || !FMath::IsFinite(HalfHeight) || Radius <= 0 || HalfHeight < Radius)
        return Reject(TEXT("window-profile"));
    FPDTraversalState Candidate;
    Candidate.Sequence = Plan.Sequence;
    Candidate.Window = const_cast<APDTraversalWindow*>(Window);
    Candidate.bExplicitWindow = true;
    if (!Window->GetLedges(Feet, Direction, Radius, Profile->Clearance, Profile->Reach,
        Candidate.FrontLedge, Candidate.BackLedge)) return Reject(TEXT("window-entry"));
    const FVector Forward = (Candidate.BackLedge - Candidate.FrontLedge).GetSafeNormal();
    Candidate.FrontNormal = -Forward;
    Candidate.Obstacle = Window->GetSpecifiedObstacle();
    UWorld* World = Window->GetWorld();
    const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
    const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PDTraversalWindowSill), false, Character);
    const FVector Size = Window->OpeningSize * Window->GetActorScale3D();
    const FVector SampleXY = (Candidate.FrontLedge + Candidate.BackLedge) * 0.5;
    const double BaseZ = Window->GetActorLocation().Z;
    double SillZ = TNumericLimits<double>::Max();
    FHitResult ResolvedSill;
    // A region may enclose the lower wall rather than begin precisely on its top.
    // Resolve a sill inside that region without applying automatic traversal limits.
    for (double StartZ : {BaseZ + Size.Z + Profile->ProbeRadius + 1,
        BaseZ + Size.Z * 0.5 + Profile->ProbeRadius + 1, BaseZ + Profile->ProbeRadius + 1})
    {
        FHitResult Sill;
        if (World->SweepSingleByChannel(Sill, FVector(SampleXY.X, SampleXY.Y, StartZ),
            FVector(SampleXY.X, SampleXY.Y, BaseZ - Profile->ProbeRadius - 1), FQuat::Identity,
            Profile->TraceChannel, FCollisionShape::MakeSphere(Profile->ProbeRadius), Query)
            && !Sill.bStartPenetrating && Sill.Time > UE_SMALL_NUMBER && Movement->IsWalkable(Sill)
            && IsStationaryObstacle(Sill.GetComponent()) && Sill.ImpactPoint.Z >= BaseZ - Profile->ProbeRadius
            && Sill.ImpactPoint.Z < SillZ)
        {
            SillZ = Sill.ImpactPoint.Z;
            ResolvedSill = Sill;
            if (!Window->GetSpecifiedObstacle()) Candidate.Obstacle = Sill.GetComponent();
        }
    }
    if (SillZ != TNumericLimits<double>::Max())
    {
        Candidate.FrontLedge.Z = Candidate.BackLedge.Z = SillZ;
        // The region only has to enclose the wall. Read the wall's actual faces as well, so a few
        // centimetres of misplacement cannot push the entry or landing capsule into it.
        const double FaceZ = SillZ - FMath::Min(1.f, Profile->ProbeRadius * 0.125f);
        auto ReadFace = [&](FVector& Ledge, const FVector& Outward)
        {
            FHitResult Face;
            if (ResolvedSill.GetComponent()->LineTraceComponent(Face, FVector(Ledge.X, Ledge.Y, FaceZ) + Outward * Radius,
                FVector(SampleXY.X, SampleXY.Y, FaceZ), Query)
                && !Face.bStartPenetrating && Face.Item == ResolvedSill.Item
                && FVector::DotProduct(Face.ImpactNormal.GetSafeNormal2D(), Outward) >= 0.5f)
                Ledge += Outward * FVector::DotProduct(Face.ImpactPoint - Ledge, Outward);
        };
        ReadFace(Candidate.FrontLedge, -Forward);
        ReadFace(Candidate.BackLedge, Forward);
    }
    Candidate.Depth = float(FVector::Dist2D(Candidate.FrontLedge, Candidate.BackLedge));
    Candidate.Height = float(Candidate.FrontLedge.Z - Feet.Z);
    // The authored region itself can anchor a route without a detectable wall face.
    if (!Candidate.Obstacle) Candidate.Obstacle = Window->Opening.Get();
    if (!IsStationaryObstacle(Candidate.Obstacle.Get())) return Reject(TEXT("window-obstacle"));
    Window->GetAdditionalFrameComponents(Candidate.WindowFrameComponents);
    // Collect separated stationary frame pieces in this wall slice. Folded-space
    // and standing-landing queries still include all of them; only the full-height
    // moving capsule excludes them while the character plays the folded montage.
    FCollisionObjectQueryParams Objects;
    Objects.AddObjectTypesToQuery(ECC_WorldStatic);
    Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
    TArray<FOverlapResult> Frames;
    const FVector FrameCenter(Window->GetActorLocation().X, Window->GetActorLocation().Y, Candidate.FrontLedge.Z + HalfHeight);
    World->OverlapMultiByObjectType(Frames, FrameCenter, Window->GetActorQuat(), Objects,
        FCollisionShape::MakeBox(FVector(Size.X * 0.5 + Profile->ProbeRadius, Size.Y * 0.5, HalfHeight + Profile->ProbeRadius)), Query);
    for (const FOverlapResult& Overlap : Frames)
    {
        UPrimitiveComponent* Frame = Overlap.GetComponent();
        if (IsStationaryObstacle(Frame) && !Cast<APawn>(Frame->GetOwner())
            && Frame->GetCollisionResponseToChannel(Capsule->GetCollisionObjectType()) == ECR_Block)
            Candidate.WindowFrameComponents.AddUnique(Frame);
    }
    Candidate.WindowFrameComponents.Remove(Candidate.Obstacle);
    for (const auto& Frame : Candidate.WindowFrameComponents)
        if (!IsStationaryObstacle(Frame.Get())) return Reject(TEXT("window-obstacle"));
    Candidate.bHasBackLedge = true;
    const float CrouchedHalfHeight = Character->GetCharacterMovement()->GetCrouchedHalfHeight()
        * Character->GetCapsuleComponent()->GetShapeScale();
    const float FoldedHalfHeight = FMath::IsFinite(CrouchedHalfHeight)
        ? FMath::Clamp(CrouchedHalfHeight, Radius, HalfHeight) : HalfHeight;
    for (const float CheckHeight : {HalfHeight, FoldedHalfHeight})
    {
        FPDTraversalState Checked = Candidate;
        if (CheckClearance(Window->GetWorld(), Character, Profile, Feet, Radius, HalfHeight, CheckHeight, Checked, Failure))
        {
            if (!SetWindowMontage(Checked, Failure)) return false;
            Plan = MoveTemp(Checked);
            return true;
        }
    }
    return false;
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
    if (RequestedDirection.ContainsNaN() || !PDTraversalGeometry::IsValidSpaceProfile(Definition)) return Refuse(TEXT("profile"));
    const FVector Direction = FVector(RequestedDirection.X, RequestedDirection.Y, 0).GetSafeNormal();
    if (Direction.IsNearlyZero() || FVector::DotProduct(Direction, Character->GetActorForwardVector().GetSafeNormal2D()) < 0.5f) return Refuse(TEXT("direction"));
    FVector Center;
    float Radius = 0.f, HalfHeight = 0.f;
    if (!GetExecutionCapsule(Center, Radius, HalfHeight) || !CanStandForTraversal()) return Refuse(TEXT("standing-room"));
    const FVector Feet = Center - FVector(0,0,HalfHeight);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PDTraversalProbe), false, Character);
    const FCollisionShape ProbeShape = FCollisionShape::MakeSphere(Definition->ProbeRadius);
    const float CrouchedHalfHeight = Movement->GetCrouchedHalfHeight() * Capsule->GetShapeScale();
    const float FoldedHalfHeight = FMath::IsFinite(CrouchedHalfHeight) ? FMath::Clamp(CrouchedHalfHeight, Radius, HalfHeight) : HalfHeight;
    const float SurfaceInset = FMath::Min(1.f, Definition->ProbeRadius * 0.125f);
    const double MaxLedgeDistance = double(Definition->Reach) + Definition->ProbeRadius;
    const TCHAR* LastFailure = TEXT("face");
    const APDTraversalWindow* NearestWindow = nullptr;
    double NearestDistance = TNumericLimits<double>::Max();
    for (TActorIterator<APDTraversalWindow> It(GetWorld()); It; ++It)
    {
        FVector Front, Back;
        // Match the region before checking one-way permission, so automatic detection
        // cannot bypass an authored window's blocked direction or blocked exit.
        if (!It->GetLedges(Feet, Direction, Radius, Definition->Clearance, Definition->Reach, Front, Back, false)) continue;
        const double Distance = FVector::DistSquared(Feet, Front);
        if (!NearestWindow || Distance < NearestDistance
            || (Distance == NearestDistance && It->GetPathName() < NearestWindow->GetPathName()))
        { NearestWindow = *It; NearestDistance = Distance; }
    }
    if (NearestWindow)
    {
        if (!BuildWindowPlan(NearestWindow, Character, Definition, Feet, Direction, Radius, HalfHeight, Plan, LastFailure))
            return Refuse(LastFailure);
        return true;
    }
    if (!PDTraversalGeometry::IsValidProfile(Definition)) return Refuse(TEXT("profile"));
    auto RejectCandidate = [&](const TCHAR* Reason) { LastFailure = Reason; return false; };
    auto TryGeometry = [&](const FHitResult& Face, const FHitResult& Top, float ClearanceHalfHeight)
    {
        if (Top.bStartPenetrating || Top.GetComponent() != Face.GetComponent() || Top.Item != Face.Item || !Movement->IsWalkable(Top))
            return RejectCandidate(TEXT("top"));
        const float Height = float(Top.ImpactPoint.Z - Feet.Z);
        if (Height < Definition->MinHeight || Height > Definition->MaxHeight) return RejectCandidate(TEXT("height"));

        // Resolve the front edge at the accepted surface height. A car's lower door
        // panel and its walkable roof do not share the same horizontal edge.
        FHitResult Front;
        const FVector FrontStart(Center.X, Center.Y, Top.ImpactPoint.Z - SurfaceInset);
        const FVector InsideTop = Top.ImpactPoint - Face.ImpactNormal.GetSafeNormal2D() * SurfaceInset;
        const FVector FrontEnd(InsideTop.X, InsideTop.Y, FrontStart.Z);
        if (!GetWorld()->LineTraceSingleByChannel(Front, FrontStart, FrontEnd, Definition->TraceChannel, Query)
            || Front.bStartPenetrating || Front.GetComponent() != Face.GetComponent() || Front.Item != Face.Item)
            return RejectCandidate(TEXT("front-edge"));
        const FVector Forward = -Front.ImpactNormal.GetSafeNormal2D();
        if (Forward.IsNearlyZero() || FVector::DotProduct(Forward, Direction) < 0.5f) return RejectCandidate(TEXT("approach"));

        FPDTraversalState Candidate;
        Candidate.Sequence = Plan.Sequence; Candidate.Obstacle = Face.GetComponent(); Candidate.FrontNormal = -Forward;
        Candidate.FrontLedge = FVector(Front.ImpactPoint.X, Front.ImpactPoint.Y, Top.ImpactPoint.Z);
        Candidate.Height = Height;
        if (FVector::Dist2D(Feet, Candidate.FrontLedge) > MaxLedgeDistance) return RejectCandidate(TEXT("reach"));
        // Trace through both faces of this component, including a thin fence. Other
        // geometry is still checked along the crossing and at the standing exit.
        FHitResult Back;
        const FVector ReverseStart = Candidate.FrontLedge + Forward * Definition->MaxDepth - FVector(0,0,SurfaceInset);
        const FVector ReverseEnd = Candidate.FrontLedge - Forward * SurfaceInset - FVector(0,0,SurfaceInset);
        Candidate.Depth = Definition->MaxDepth;
        if (Candidate.Obstacle->LineTraceComponent(Back, ReverseStart, ReverseEnd, Query)
            && !Back.bStartPenetrating && Back.Item == Face.Item
            && FVector::DotProduct(Back.ImpactNormal.GetSafeNormal2D(), Forward) >= 0.5f)
        {
            Candidate.BackLedge = FVector(Back.ImpactPoint.X, Back.ImpactPoint.Y, Candidate.FrontLedge.Z);
            Candidate.Depth = FVector::Dist2D(Candidate.FrontLedge, Candidate.BackLedge);
            Candidate.bHasBackLedge = true;
        }
        if (!PDTraversalGeometry::CheckClearance(GetWorld(), Character, Definition, Feet, Radius, HalfHeight,
            ClearanceHalfHeight, Candidate, LastFailure)) return false;
        Plan = MoveTemp(Candidate);
        return true;
    };

    // Bound work per jump even if an authored profile has very large search limits.
    auto ProbeSteps = [](float Span, float Spacing)
    { return FMath::Max(1, FMath::CeilToInt(FMath::Min(Span / Spacing, 32.f))); };
    const int32 HeightSteps = ProbeSteps(Definition->MaxHeight - Definition->MinHeight, Definition->ProbeRadius * 2.f);
    for (int32 HeightIndex = 0; HeightIndex <= HeightSteps; ++HeightIndex)
    {
        // A blocked low plinth must not hide the fence or ledge above it. Ordinary
        // steps below MinHeight continue to use CharacterMovement's step-up.
        const float ProbeHeight = FMath::Lerp(Definition->MinHeight, Definition->MaxHeight, float(HeightIndex) / HeightSteps);
        const FVector Start = Feet + FVector(0,0,ProbeHeight);
        FHitResult Face;
        if (!GetWorld()->SweepSingleByChannel(Face, Start, Start + Direction * Definition->Reach, FQuat::Identity,
            Definition->TraceChannel, ProbeShape, Query) || Face.bStartPenetrating || !Face.GetComponent()
            || !PDTraversalGeometry::IsStationaryObstacle(Face.GetComponent())) continue;
        const FVector Forward = -Face.ImpactNormal.GetSafeNormal2D();
        if (Forward.IsNearlyZero() || FVector::DotProduct(Forward, Direction) < 0.5f) { LastFailure = TEXT("approach"); continue; }
        const float MaxOffset = float(FMath::Min(double(Definition->MaxDepth), MaxLedgeDistance - FVector::Dist2D(Feet, Face.ImpactPoint)));
        if (MaxOffset < SurfaceInset) continue;
        const int32 TopSteps = ProbeSteps(MaxOffset - SurfaceInset, Definition->ProbeRadius);
        for (int32 TopIndex = 0; TopIndex <= TopSteps; ++TopIndex)
        {
            const float Offset = FMath::Lerp(SurfaceInset, MaxOffset, float(TopIndex) / TopSteps);
            const FVector TopSample = Face.ImpactPoint + Forward * Offset;
            FHitResult Top;
            // Begin above this face sample, inside a possible window opening.
            // Starting every ray at MaxHeight instead hits the window's lintel.
            const double TopStartZ = Feet.Z + FMath::Min(Definition->MaxHeight, ProbeHeight + Definition->ProbeRadius)
                + Definition->ProbeRadius + SurfaceInset;
            if (!GetWorld()->SweepSingleByChannel(Top,
                FVector(TopSample.X, TopSample.Y, TopStartZ),
                FVector(TopSample.X, TopSample.Y, Feet.Z + Definition->MinHeight - Definition->ProbeRadius),
                FQuat::Identity, Definition->TraceChannel, ProbeShape, Query)) { LastFailure = TEXT("top"); continue; }
            if (TryGeometry(Face, Top, HalfHeight)
                || (FoldedHalfHeight < HalfHeight && TryGeometry(Face, Top, FoldedHalfHeight)))
            {
                // Only evaluate PoseSearch for the accepted geometry, once per plan.
                if (!SelectMontage(Plan)) return Refuse(TEXT("selection"));
                // Vault/Hurdle fold the body through an opening. Mantle remains
                // standing and must pass the full-height clearance checks.
                if (Plan.bUsesFoldedClearance && Plan.Action != EPDTraversalAction::Vault && Plan.Action != EPDTraversalAction::Hurdle)
                    return Refuse(TEXT("folded-action"));
                return true;
            }
        }
    }
    return Refuse(LastFailure);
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
    if (!Ability || !Body.IsValid() || !Body->IsAlive() || Plan.Sequence <= 0 || !Plan.Montage || LocalState.bActive
        || !PDTraversalGeometry::IsStationaryObstacle(Plan.Obstacle.Get())) return false;
    if (Plan.bExplicitWindow && (!IsValid(Plan.Window) || !Plan.Window->bEnabled)) return false;
    for (const auto& Frame : Plan.WindowFrameComponents)
        if (!PDTraversalGeometry::IsStationaryObstacle(Frame.Get())) return false;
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
    if (!LocalState.bActive || LocalState.Obstacle != State.Obstacle)
        ActiveObstacleTransform = State.Obstacle ? State.Obstacle->GetComponentTransform() : FTransform::Identity;
    if (!LocalState.bActive || LocalState.Window != State.Window)
        ActiveWindowTransform = State.Window ? State.Window->GetActorTransform() : FTransform::Identity;
    const bool bWindowFramesChanged = !LocalState.bActive || LocalState.Obstacle != State.Obstacle
        || LocalState.WindowFrameComponents != State.WindowFrameComponents;
    if (bWindowFramesChanged)
    {
        for (const auto& Frame : IgnoredWindowFrames)
            if (Frame.IsValid()) Character->GetCapsuleComponent()->IgnoreComponentWhenMoving(Frame.Get(), false);
        IgnoredWindowFrames.Reset();
        ActiveWindowFrameTransforms.Reset();
    }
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
    // The old primary can become an extra frame (and vice versa) after server correction.
    // Remove old exclusions first, then assign the new primary and extra-frame ownership.
    if (bWindowFramesChanged)
        for (UPrimitiveComponent* Frame : State.WindowFrameComponents)
        {
            ActiveWindowFrameTransforms.Add(IsValid(Frame) ? Frame->GetComponentTransform() : FTransform::Identity);
            if (IsValid(Frame) && !Character->GetCapsuleComponent()->GetMoveIgnoreComponents().Contains(Frame))
            {
                Character->GetCapsuleComponent()->IgnoreComponentWhenMoving(Frame, true);
                IgnoredWindowFrames.Add(Frame);
            }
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
        for (const auto& Frame : IgnoredWindowFrames)
            if (Frame.IsValid()) Character->GetCapsuleComponent()->IgnoreComponentWhenMoving(Frame.Get(), false);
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
    ActiveObstacleTransform = FTransform::Identity;
    ActiveWindowTransform = FTransform::Identity;
    IgnoredWindowFrames.Reset();
    ActiveWindowFrameTransforms.Reset();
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
    const bool bInvalidObstacle = !PDTraversalGeometry::IsStationaryObstacle(LocalState.Obstacle.Get())
        || !LocalState.Obstacle->GetComponentTransform().Equals(ActiveObstacleTransform);
    const bool bInvalidWindow = LocalState.bExplicitWindow && (!IsValid(LocalState.Window)
        || !LocalState.Window->bEnabled || !LocalState.Window->GetActorTransform().Equals(ActiveWindowTransform));
    bool bInvalidFrame = LocalState.WindowFrameComponents.Num() != ActiveWindowFrameTransforms.Num();
    for (int32 Index = 0; !bInvalidFrame && Index < LocalState.WindowFrameComponents.Num(); ++Index)
        bInvalidFrame = !PDTraversalGeometry::IsStationaryObstacle(LocalState.WindowFrameComponents[Index].Get())
            || !LocalState.WindowFrameComponents[Index]->GetComponentTransform().Equals(ActiveWindowFrameTransforms[Index]);
    const float MaxExecutionTime = LocalState.bExplicitWindow && LocalState.Montage
        ? (LocalState.Montage->GetPlayLength() - LocalState.StartTime) / (LocalState.PlayRate * LocalState.Montage->RateScale)
        : Definition ? Definition->MaxDuration : 0.f;
    const bool bInvalid = !Body->IsAlive() || bInvalidObstacle || bInvalidWindow || bInvalidFrame
        || !Anim || !Definition || GetWorld()->GetTimeSeconds() - ExecutionStartedAt > MaxExecutionTime + Definition->RequestTimeout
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
