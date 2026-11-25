#include "PDRaiderTerritoryController.h"

#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/RangedEnemy/PDAICoverPoint.h"
#include "PADO/AI/Zombie/PDZombie.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Core/PDViewPoint.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PDRaiderFlameAbility.h"
#include "PDRaiderStatsComponent.h"
#include "PDRaiderStatsData.h"
#include "PDRaiderZone.h"
#include "AbilitySystemComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Perception/AISense_Sight.h"
#include "Perception/AISenseConfig_Sight.h"
#include "AI/Navigation/NavigationTypes.h"
#include "Components/StateTreeAIComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Hearing.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDRaiderTerritory, Log, All);

namespace
{
	constexpr float TerritoryUpdateInterval = 0.1f;

	bool HasFlameLine(const APDRangedEnemy& Raider, const APawn& Target, const FVector& Muzzle)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(RaiderBoundaryFlame), true, &Raider);
		FHitResult Hit;
		return !Raider.GetWorld()->LineTraceSingleByChannel(Hit, Muzzle, Target.GetActorLocation(),
			PDCollisionChannel::Weapon, Params) || Hit.GetActor() == &Target;
	}

	/** Every path point after the start stays inside the zone (the start is where the raider already stands). */
	bool PathStaysInZone(const UNavigationPath* Path, const APDRaiderZone& Zone)
	{
		if (!Path || !Path->IsValid() || Path->IsPartial()) return false;
		for (int32 Index = 1; Index < Path->PathPoints.Num(); ++Index)
		{
			if (!Zone.ContainsLocation(Path->PathPoints[Index])) return false;
		}
		return true;
	}

	/** Hidden from the shooter's eye at body center and head height of a capsule with HalfHeight standing at Feet. */
	bool IsHiddenAt(const APDRangedEnemy& Raider, const APawn& Attacker, const FVector& Feet, const FVector& ThreatEye,
		const float HalfHeight, const float HeadRatio)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(RaiderBoundaryCover), true, &Attacker);
		Params.AddIgnoredActor(&Raider);
		for (const float Height : {HalfHeight, HalfHeight * HeadRatio})
		{
			FHitResult Hit;
			if (!Raider.GetWorld()->LineTraceSingleByChannel(Hit, ThreatEye, Feet + FVector(0, 0, Height),
				PDCollisionChannel::Weapon, Params) || !Hit.GetComponent() ||
				(Hit.GetComponent()->GetCollisionObjectType() != ECC_WorldStatic &&
				 Hit.GetComponent()->GetCollisionObjectType() != ECC_WorldDynamic)) return false;
		}
		return true;
	}

	bool IsCombatCandidate(const AActor* Actor)
	{
		const APawn* Pawn = Cast<APawn>(Actor);
		const APDCharacterBase* Character = Cast<APDCharacterBase>(Actor);
		return Pawn && (Pawn->IsPlayerControlled() || Actor->IsA<APDZombie>()) && (!Character || Character->IsAlive());
	}
}

bool APDRaiderTerritoryController::IsRaiderPawn(const AActor* Actor)
{
	const APawn* Pawn = Cast<APawn>(Actor);
	return Pawn && Pawn->GetController() && Pawn->GetController()->IsA<APDRaiderTerritoryController>();
}

ETeamAttitude::Type APDRaiderTerritoryController::GetTeamAttitudeTowards(const AActor& Other) const
{
	return Other.IsA<APDZombie>() ? ETeamAttitude::Hostile : Super::GetTeamAttitudeTowards(Other);
}

void APDRaiderTerritoryController::OnPossess(APawn* InPawn)
{
	ZoneCache.Reset();
	StatsCache.Reset();
	bStatsCached = false;
	Perception->OnTargetPerceptionUpdated.Remove(this, GET_FUNCTION_NAME_CHECKED(ThisClass, OnTargetPerceptionUpdated));
	Perception->OnTargetPerceptionUpdated.AddUniqueDynamic(this, &ThisClass::HandleTerritoryPerception);
	if (APDRangedEnemy* Raider = Cast<APDRangedEnemy>(InPawn))
	{
		Raider->OnEnemyDamaged.AddUniqueDynamic(this, &ThisClass::HandleRaiderDamaged);
	}
	Super::OnPossess(InPawn);
	if (HasAuthority())
	{
		GetWorldTimerManager().SetTimer(TerritoryTimer, this, &ThisClass::UpdateTerritory, TerritoryUpdateInterval, true);
	}
}

void APDRaiderTerritoryController::OnUnPossess()
{
	GetWorldTimerManager().ClearTimer(TerritoryTimer);
	StopReactionRun();
	SetRetreatFacing(false);
	SetGuardSight(false);
	bHeardGunshot = false;
	if (APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetPawn()))
	{
		StandUpFromCover(*Raider);
		Raider->OnEnemyDamaged.RemoveDynamic(this, &ThisClass::HandleRaiderDamaged);
	}
	FinishPursuit();
	PursuitTarget.Reset();
	BoundaryAttacker.Reset();
	BoundaryFlameGoal.Reset();
	NextFlamePositionCheck = 0.0;
	BoundaryCorrectionUntil = 0.0;
	BoundaryRetreatGoal.Reset();
	BoundaryApproachUntil = BoundaryGuardUntil = 0.0;
	ReturnHomeUntil = 0.0;
	PursuitBlockedTarget.Reset();
	PursuitBlockedUntil = 0.0;
	ZoneCache.Reset();
	StatsCache.Reset();
	bStatsCached = false;
	Super::OnUnPossess();
}

void APDRaiderTerritoryController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(TerritoryTimer);
	Super::EndPlay(EndPlayReason);
}

APDRaiderZone* APDRaiderTerritoryController::GetZone() const
{
	if (!ZoneCache.IsValid()) ZoneCache = APDRaiderZone::FindZoneForPawn(GetPawn());
	return ZoneCache.Get();
}

const FPDRaiderTerritoryStats& APDRaiderTerritoryController::GetTerritoryStats() const
{
	static const FPDRaiderTerritoryStats Defaults;
	// Looked up once per pawn (several times per update otherwise). Live edits change the same asset, so they still apply.
	if (!bStatsCached && GetPawn())
	{
		StatsCache = UPDRaiderStatsComponent::FindStats(GetPawn());
		bStatsCached = true;
	}
	const UPDRaiderStatsData* Stats = StatsCache.Get();
	return Stats ? Stats->Territory : Defaults;
}

bool APDRaiderTerritoryController::IsHostile_Implementation(AActor* Candidate) const
{
	APDRaiderZone* Zone = GetZone();
	const APawn* Raider = GetPawn();
	// Without a zone (none placed, or it was removed) the raider fights like a normal ranged enemy instead of going passive.
	if (!Zone) return Super::IsHostile_Implementation(Candidate);
	// A raider pushed slightly past the boundary (crowding at the edge) still counts as inside and keeps its targets.
	if (!Raider || !Zone->ContainsLocation(Raider->GetActorLocation(), GetTerritoryStats().EdgeTolerance)
		|| !IsCombatCandidate(Candidate)) return false;
	if (Zone->ContainsLocation(Candidate->GetActorLocation()))
	{
		// Remember who entered the zone, so stepping just outside the boundary does not end the fight.
		Zone->Engage(*Candidate);
		return true;
	}
	// Outside the zone: only the shooter being guarded against, and enemies already fought within the keep distance.
	return BoundaryAttacker.Get() == Candidate || Zone->IsEngagedWithinKeepDistance(*Candidate);
}

void APDRaiderTerritoryController::FocusOnTarget(AActor& Target)
{
	CurrentTarget = &Target;
	// Starts the combat focus if it is not active yet (saves and switches the movement settings).
	BeginCombatFocus();
	// Already fighting someone else (e.g. a zombie): BeginCombatFocus returns early, so point the focus at the new
	// target here. The shot follows the AI aim, so without this the body keeps facing the old target while firing.
	SetFocus(&Target);
	if (const ACharacter* Body = Cast<ACharacter>(GetPawn()))
	{
		// A StateTree task leaving its state can restore orient-to-movement while the combat focus stays active.
		if (UCharacterMovementComponent* Movement = Body->GetCharacterMovement())
		{
			Movement->bOrientRotationToMovement = false;
			Movement->bUseControllerDesiredRotation = true;
		}
	}
}

void APDRaiderTerritoryController::SetRetreatFacing(const bool bFaceFocus)
{
	const ACharacter* Body = Cast<ACharacter>(GetPawn());
	UCharacterMovementComponent* Movement = Body ? Body->GetCharacterMovement() : nullptr;
	if (!Movement || bFaceFocus == bRetreatFacing) return;
	if (bFaceFocus)
	{
		bSavedOrientRotationToMovement = Movement->bOrientRotationToMovement;
		bSavedUseControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
		Movement->bOrientRotationToMovement = false;
		Movement->bUseControllerDesiredRotation = true;
	}
	else
	{
		Movement->bOrientRotationToMovement = bSavedOrientRotationToMovement;
		Movement->bUseControllerDesiredRotation = bSavedUseControllerDesiredRotation;
	}
	bRetreatFacing = bFaceFocus;
}

void APDRaiderTerritoryController::StandUpFromCover(APDRangedEnemy& Raider)
{
	if (!bCoverCrouched) return;
	Raider.RequestCoverPosture(EPDAICoverPosture::Standing);
	bCoverCrouched = false;
}

bool APDRaiderTerritoryController::CanSeeTarget(const AActor& Target) const
{
	const FActorPerceptionInfo* Info = Perception ? Perception->GetActorInfo(Target) : nullptr;
	return Info && Info->IsSenseActive(UAISense::GetSenseID<UAISense_Sight>());
}

void APDRaiderTerritoryController::UpdateReactionRun()
{
	const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetPawn());
	if (!Raider || !Raider->IsAlive())
	{
		StopReactionRun();
		return;
	}
	if (bHeardGunshot && !HasNoiseToInvestigate()) bHeardGunshot = false;
	AActor* Target = GetCurrentTarget();
	const bool bFighting = Target && IsHostile(Target);
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bChasing = PursuitTarget.IsValid() && bPausedForPursuit;
	const bool bHeadingToBoundary = BoundaryAttacker.IsValid() && BoundaryGuardUntil <= 0.0 && Now < BoundaryApproachUntil;
	const bool bCheckingGunshot = bHeardGunshot && !bFighting && !BoundaryAttacker.IsValid() && ReturnHomeUntil <= 0.0;
	const UPDRaiderFlameState* Flame = Raider->FindComponentByClass<UPDRaiderFlameState>();
	if (!(bChasing || bHeadingToBoundary || bCheckingGunshot) ||
		(Flame && (Flame->IsCommittedAttack() || Flame->IsMoveSpeedOverridden())))
	{
		StopReactionRun();
		return;
	}
	// Raise the move speed attribute: every AI speed change (cover run, search sweep, flamethrower) keeps the scale,
	// so they all stay consistent while running and after.
	UAbilitySystemComponent* ASC = Raider->GetAbilitySystemComponent();
	const UCharacterMovementComponent* Movement = Raider->GetCharacterMovement();
	const UPDRaiderStatsData* Stats = StatsCache.IsValid() ? StatsCache.Get() : UPDRaiderStatsComponent::FindStats(Raider);
	const float RunSpeed = (Stats ? Stats : GetDefault<UPDRaiderStatsData>())->ReactionMoveSpeed;
	if (!ASC || !Movement || Movement->MaxWalkSpeed <= 1.0f) return;
	if (bReactionRunning)
	{
		// Another system changed its walking speed during the run (e.g. a search sweep): aim at the run speed again
		// instead of multiplying the new speed by the old boost, and never slow down something already faster.
		const float CurrentBase = ASC->GetNumericAttributeBase(UPDMovementAttributeSet::GetMoveSpeedAttribute());
		if (CurrentBase <= 0.0f) return;
		const float Unboosted = FMath::Max(1.0f, Movement->MaxWalkSpeed * SavedMoveSpeedBase / CurrentBase);
		const float NewBase = SavedMoveSpeedBase * FMath::Max(Unboosted, RunSpeed) / Unboosted;
		if (!FMath::IsNearlyEqual(NewBase, CurrentBase, CurrentBase * 0.01f))
		{
			ASC->SetNumericAttributeBase(UPDMovementAttributeSet::GetMoveSpeedAttribute(), NewBase);
		}
		return;
	}
	if (Movement->MaxWalkSpeed >= RunSpeed) return;
	SavedMoveSpeedBase = ASC->GetNumericAttributeBase(UPDMovementAttributeSet::GetMoveSpeedAttribute());
	bReactionRunning = true;
	ASC->SetNumericAttributeBase(UPDMovementAttributeSet::GetMoveSpeedAttribute(),
		SavedMoveSpeedBase * RunSpeed / Movement->MaxWalkSpeed);
}

void APDRaiderTerritoryController::StopReactionRun()
{
	if (!bReactionRunning) return;
	bReactionRunning = false;
	const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetPawn());
	if (UAbilitySystemComponent* ASC = Raider ? Raider->GetAbilitySystemComponent() : nullptr)
	{
		ASC->SetNumericAttributeBase(UPDMovementAttributeSet::GetMoveSpeedAttribute(), SavedMoveSpeedBase);
	}
}

FVector APDRaiderTerritoryController::GetBoundaryEdge(const APDRaiderZone& Zone, const APDRangedEnemy& Raider,
	const APawn& Attacker) const
{
	const FPDRaiderTerritoryStats& T = GetTerritoryStats();
	const FVector Center = Zone.GetActorLocation();
	const float Inset = Raider.GetCapsuleComponent()->GetScaledCapsuleRadius() + T.BoundaryArrivalRadius;
	const float InnerRadius = FMath::Max(1.0f, Zone.GetZoneRadius() - Inset);
	FVector Direction = (Attacker.GetActorLocation() - Center).GetSafeNormal2D();
	int32 Count = 1;
	const int32 Slot = Zone.GetBoundarySlot(Raider, Attacker, Count);
	if (Count > 1 && T.BoundarySpacing > 0.0f)
	{
		// Spread the raiders along the boundary instead of sending them all to one spot.
		const float StepDegrees = FMath::RadiansToDegrees(T.BoundarySpacing / InnerRadius);
		Direction = Direction.RotateAngleAxis((Slot - (Count - 1) * 0.5f) * StepDegrees, FVector::UpVector);
	}
	FVector Edge = Center + Direction * InnerRadius;
	Edge.Z = Raider.GetActorLocation().Z;
	return Edge;
}

void APDRaiderTerritoryController::HandleTerritoryPerception(AActor* Actor, FAIStimulus Stimulus)
{
	if (Stimulus.Type != UAISense::GetSenseID<UAISense_Hearing>())
	{
		OnTargetPerceptionUpdated(Actor, Stimulus);
		return;
	}
	const APDRaiderZone* Zone = GetZone();
	if (!HasAuthority() || !GetPawn() || !Zone || !IsCombatCandidate(Actor)
		|| !Stimulus.WasSuccessfullySensed() || !Zone->ContainsLocation(Stimulus.StimulusLocation)
		|| PursuitTarget.IsValid() || BoundaryAttacker.IsValid() || ReturnHomeUntil > 0.0) return;

	TargetSensing->RememberNoise(Stimulus.StimulusLocation);
	// A gunshot is checked at a run (see UpdateReactionRun); other sounds at the normal pace.
	if (Stimulus.Tag == TEXT("Gunshot")) bHeardGunshot = true;
	OnDecisionChanged.Broadcast();
}

void APDRaiderTerritoryController::PursueUnderFire(APawn& Shooter)
{
	const FPDRaiderTerritoryStats& T = GetTerritoryStats();
	APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetPawn());
	const APDRaiderZone* Zone = GetZone();
	if (!HasAuthority() || !Raider || !Raider->IsAlive() || !Zone || !IsCombatCandidate(&Shooter)) return;
	const FVector Location = Raider->GetActorLocation();
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bOutside = !Zone->ContainsLocation(Shooter.GetActorLocation());
	if (bOutside && !Shooter.IsPlayerControlled()) return;
	if (BoundaryAttacker.Get() == &Shooter) LastBoundaryAttackTime = Now;
	// The guarded shooter has not attacked for a while: a new shooter may take over (co-op, several shooters).
	const bool bGuardQuiet = BoundaryAttacker.IsValid() && Now - LastBoundaryAttackTime >= T.AttackerSwitchSeconds;
	const double ShooterDistance = FVector::DistSquared(Location, Shooter.GetActorLocation());
	AActor* Priority = GetCurrentTarget();
	if (Priority != &Shooter && IsHostile(Priority) &&
		FVector::DistSquared(Location, Priority->GetActorLocation()) < ShooterDistance &&
		!(Priority == BoundaryAttacker.Get() && bGuardQuiet)) return;
	if (bOutside)
	{
		if (BoundaryAttacker.Get() != &Shooter)
		{
			if (BoundaryAttacker.IsValid() && IsCombatCandidate(BoundaryAttacker.Get()) && !bGuardQuiet &&
				FVector::DistSquared(Location, BoundaryAttacker->GetActorLocation()) < ShooterDistance) return;
			EndBoundaryGuard(*Raider, false);
			PursuitTarget.Reset();
			BoundaryAttacker = &Shooter;
			bBackupShouted = false;
			LastBoundaryAttackTime = Now;
			BoundaryApproachUntil = Now + T.PursuitSeconds;
			LastBoundaryApproachProgress = Location;
		}
		else if (BoundaryGuardUntil > 0.0)
		{
			BoundaryGuardUntil = Now + T.BoundaryGuardSeconds;
		}
		UpdateBoundaryGuard(*Zone, *Raider, Now);
		return;
	}
	if (BoundaryAttacker.IsValid() || ReturnHomeUntil > 0.0) EndBoundaryGuard(*Raider, false);
	// Already fighting this shooter by sight (shooting, cover): keep fighting instead of breaking off to run at him.
	// Also while a chase to him was just found blocked: fight from here.
	const bool bFightingShooter = GetCurrentTarget() == &Shooter && CanSeeTarget(Shooter);
	if (bFightingShooter || (PursuitBlockedTarget.Get() == &Shooter && Now < PursuitBlockedUntil))
	{
		if (PursuitTarget.Get() == &Shooter)
		{
			FinishPursuit();
			PursuitTarget.Reset();
		}
		RequestTargetRefresh();
		return;
	}
	if (PursuitTarget.Get() != &Shooter)
	{
		FinishPursuit();
		PursuitTarget = &Shooter;
		LastPursuitProgress = Location;
		LastPursuitProgressTime = Now;
		UE_LOG(LogPDRaiderTerritory, Verbose, TEXT("%s acquired attacker %s"), *GetName(), *Shooter.GetName());
	}
	PursuitUntil = Now + T.PursuitSeconds;
	RequestTargetRefresh();
	UpdatePursuit();
}

bool APDRaiderTerritoryController::ClaimBackupShout(const APawn& /*Shooter*/)
{
	// One shout per guard, also when a second shooter keeps hitting the boss while it guards against the first.
	if (!BoundaryAttacker.IsValid()) return true;
	if (bBackupShouted) return false;
	bBackupShouted = true;
	return true;
}

void APDRaiderTerritoryController::HandleRaiderDamaged(AActor* DamageSource, float Damage)
{
	APawn* Shooter = Cast<APawn>(DamageSource);
	if (Damage <= 0.0f || !Shooter) return;
	PursueUnderFire(*Shooter);
	if (const APDRaiderZone* Zone = GetZone())
	{
		if (const APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetPawn()))
		{
			Zone->AlertNearbyRaiders(*Shooter, *Raider);
		}
	}
}

FPathFollowingRequestResult APDRaiderTerritoryController::MoveTo(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr* OutPath)
{
	const APDRaiderZone* Zone = GetZone();
	if (!Zone) return Super::MoveTo(MoveRequest, OutPath);
	// While guarding or walking home only the territory logic moves the raider, except the boss's steps during a
	// committed flame burst (the guard logic waits for the burst to end; the zone checks below still apply).
	const UPDRaiderFlameState* Flame = GetPawn() ? GetPawn()->FindComponentByClass<UPDRaiderFlameState>() : nullptr;
	const bool bFlameStep = Flame && Flame->IsCommittedAttack();
	if ((BoundaryAttacker.IsValid() || ReturnHomeUntil > 0.0) && !bAllowTerritoryMove && !bFlameStep) return FPathFollowingRequestResult();
	const AActor* GoalActor = MoveRequest.GetGoalActor();
	const FVector Goal = GoalActor ? GoalActor->GetActorLocation() : MoveRequest.GetGoalLocation();
	if (!Zone->ContainsLocation(Goal)) return FPathFollowingRequestResult();

	FNavPathSharedPtr Path;
	const FPathFollowingRequestResult Result = Super::MoveTo(MoveRequest, &Path);
	if (Path.IsValid())
	{
		const TArray<FNavPathPoint>& Points = Path->GetPathPoints();
		for (int32 Index = 1; Index < Points.Num(); ++Index)
		{
			if (Zone->ContainsLocation(Points[Index].Location)) continue;
			StopMovement();
			return FPathFollowingRequestResult();
		}
	}
	if (OutPath) *OutPath = Path;
	return Result;
}

void APDRaiderTerritoryController::UpdateTerritory()
{
	const APDRaiderZone* Zone = GetZone();
	APDRangedEnemy* Raider = Cast<APDRangedEnemy>(GetPawn());
	UpdateReactionRun();
	if (!Zone || !Raider || !Raider->IsAlive())
	{
		// Undo the territory movement settings too (facing, crouch, sight), so a raider without a zone fights normally.
		SetRetreatFacing(false);
		SetGuardSight(false);
		if (Raider) StandUpFromCover(*Raider);
		FinishPursuit();
		PursuitTarget.Reset();
		BoundaryAttacker.Reset();
		BoundaryFlameGoal.Reset();
		NextFlamePositionCheck = 0.0;
		BoundaryCorrectionUntil = 0.0;
		BoundaryRetreatGoal.Reset();
		BoundaryApproachUntil = BoundaryGuardUntil = 0.0;
		ReturnHomeUntil = 0.0;
		// Dead raiders do not come back: stop the territory updates on the corpse.
		if (Raider && !Raider->IsAlive()) GetWorldTimerManager().ClearTimer(TerritoryTimer);
		return;
	}
	TrimOutsideInvestigation(*Zone);
	const UPathFollowingComponent* Following = GetPathFollowingComponent();
	const FNavPathSharedPtr Path = Following ? Following->GetPath() : nullptr;
	if (Path.IsValid() && Following->GetStatus() == EPathFollowingStatus::Moving
		&& (!Zone->ContainsLocation(Path->GetEndLocation()) || !Zone->ContainsLocation(Following->GetCurrentTargetLocation())))
	{
		StopMovement();
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (ReturnHomeUntil > 0.0 && UpdateHomeReturn(*Zone, *Raider, Now)) return;
	if (BoundaryAttacker.IsValid() || BoundaryApproachUntil > 0.0)
	{
		UpdateBoundaryGuard(*Zone, *Raider, Now);
		return;
	}
	// Pushed past the tolerance while not guarding (it stops fighting out there): walk back home inside the zone.
	if (!Zone->ContainsLocation(Raider->GetActorLocation(), GetTerritoryStats().EdgeTolerance))
	{
		PursuitTarget.Reset();
		PauseForTerritoryMove();
		EndBoundaryGuard(*Raider, true);
		return;
	}
	if (AActor* Target = GetCurrentTarget(); Target && !IsHostile(Target))
	{
		Raider->SetCoverHold(false);
		StopFirePositionMove();
		SelectVisibleTarget();
		if (!GetCurrentTarget()) StopMovement();
	}
	UpdatePursuit();
}

bool APDRaiderTerritoryController::UpdateHomeReturn(const APDRaiderZone& Zone, const APDRangedEnemy& Raider, double Now)
{
	const FPDRaiderTerritoryStats& T = GetTerritoryStats();
	FVector Home;
	const FVector Here = Raider.GetActorLocation();
	// Someone walked into the zone while the raider was heading home: fight instead of finishing the walk.
	AActor* Target = GetCurrentTarget();
	const bool bIntruderSeen = Target && IsHostile(Target) && Zone.ContainsLocation(Target->GetActorLocation());
	if (!bIntruderSeen && Now < ReturnHomeUntil && Zone.GetHomeForPawn(&Raider, Home) && Zone.ContainsLocation(Home) &&
		FVector::DistSquared2D(Home, Here) > FMath::Square(T.BoundaryArrivalRadius))
	{
		// Give a long or winding route time to finish as long as the pawn is moving.
		if (FVector::DistSquared2D(Here, LastHomeReturnProgress) >= FMath::Square(T.ApproachProgressDistance))
		{
			LastHomeReturnProgress = Here;
			ReturnHomeUntil = Now + T.ReturnHomeSeconds;
		}
		MoveWithinTerritory(Home, T.BoundaryArrivalRadius);
		return true;
	}
	ReturnHomeUntil = 0.0;
	FinishPursuit();
	RequestTargetRefresh();
	return false;
}

void APDRaiderTerritoryController::UpdatePursuit()
{
	const FPDRaiderTerritoryStats& T = GetTerritoryStats();
	APawn* Shooter = PursuitTarget.Get();
	const double Now = GetWorld()->GetTimeSeconds();
	const APDCharacterBase* ShooterCharacter = Cast<APDCharacterBase>(Shooter);
	const APDRaiderZone* Zone = GetZone();
	// The chase stays inside the zone. A shooter who left (by more than the hysteresis) is still fought by sight while
	// engaged, not chased.
	if (!Shooter || Now >= PursuitUntil || !IsHostile(Shooter) || (ShooterCharacter && !ShooterCharacter->IsAlive())
		|| !Zone || !Zone->ContainsLocation(Shooter->GetActorLocation(), T.ShooterZoneHysteresis))
	{
		if (PursuitTarget.IsValid() || bPausedForPursuit)
		{
			FinishPursuit();
			PursuitTarget.Reset();
			ClearHitDirectionInvestigation();
		}
		return;
	}
	const FVector Here = GetPawn()->GetActorLocation();
	AActor* Visible = GetCurrentTarget();
	const double ShooterDistance = FVector::DistSquared(Here, Shooter->GetActorLocation());
	// Hand over to normal combat once the shooter is the visible target (at any distance: the raider can shoot him),
	// or a closer enemy is in sight.
	if (Visible && IsHostile(Visible) &&
		((Visible != Shooter && FVector::DistSquared(Here, Visible->GetActorLocation()) < ShooterDistance)
			|| (Visible == Shooter && (CanSeeTarget(*Shooter) || ShooterDistance <= FMath::Square(T.CombatHandoffDistance)))))
	{
		FinishPursuit();
		PursuitTarget.Reset();
		return;
	}
	PauseForTerritoryMove();
	// No progress for a while (blocked by props, unreachable ledge): stop chasing instead of standing still.
	if (FVector::DistSquared2D(Here, LastPursuitProgress) >= FMath::Square(T.ApproachProgressDistance))
	{
		LastPursuitProgress = Here;
		LastPursuitProgressTime = Now;
	}
	else if (Now - LastPursuitProgressTime >= T.PursuitStuckSeconds)
	{
		BlockPursuit(*Shooter, Now);
		return;
	}
	if (Now < NextPursuitMove) return;
	const UPathFollowingComponent* Following = GetPathFollowingComponent();
	if (PursuitMove.IsValid() && Following && Following->GetCurrentRequestId() == PursuitMove
		&& Following->GetStatus() == EPathFollowingStatus::Moving) return;

	NextPursuitMove = Now + T.MoveRetrySeconds;
	FAIMoveRequest Request(Shooter);
	Request.SetAcceptanceRadius(T.PursuitAcceptanceRadius);
	Request.SetAllowPartialPath(false);
	const FPathFollowingRequestResult Result = MoveTo(Request, nullptr);
	PursuitMove = Result.MoveId;
	UE_LOG(LogPDRaiderTerritory, VeryVerbose, TEXT("%s pursuit move to %s returned %d"),
		*GetName(), *Shooter->GetName(), static_cast<int32>(Result.Code));
	// No path inside the zone (or the route leaves it): the shooter cannot be reached from here.
	if (Result.Code == EPathFollowingRequestResult::Failed) BlockPursuit(*Shooter, Now);
}

void APDRaiderTerritoryController::BlockPursuit(APawn& Shooter, const double Now)
{
	const FPDRaiderTerritoryStats& T = GetTerritoryStats();
	UE_LOG(LogPDRaiderTerritory, Verbose, TEXT("%s cannot reach %s, fights from here"), *GetName(), *Shooter.GetName());
	PursuitBlockedTarget = &Shooter;
	PursuitBlockedUntil = Now + T.PursuitBlockedSeconds;
	FinishPursuit();
	PursuitTarget.Reset();
	RequestTargetRefresh();
}

AActor* APDRaiderTerritoryController::FindCloserVisibleInZone(const APDRaiderZone& Zone, const APDRangedEnemy& Raider,
	const APawn& Attacker) const
{
	if (!TargetSensing || !Perception) return nullptr;
	TArray<AActor*> Seen;
	// The sensing list only reads perception; it does not change the current target like SelectVisibleTarget.
	TargetSensing->CollectVisibleTargets(*this, Raider, *Perception, CurrentTarget.Get(),
		[this](AActor* Candidate) { return IsHostile(Candidate); }, Seen);
	const FVector Here = Raider.GetActorLocation();
	const double AttackerDistance = FVector::DistSquared(Here, Attacker.GetActorLocation());
	AActor* Best = nullptr;
	double BestDistance = AttackerDistance;
	for (AActor* Candidate : Seen)
	{
		if (!Candidate || Candidate == &Attacker || !IsHostile(Candidate) || !Zone.ContainsLocation(Candidate->GetActorLocation())) continue;
		const double Distance = FVector::DistSquared(Here, Candidate->GetActorLocation());
		if (Distance < BestDistance)
		{
			Best = Candidate;
			BestDistance = Distance;
		}
	}
	return Best;
}

void APDRaiderTerritoryController::SetGuardSight(const bool bOn)
{
	if (bOn == bGuardSight || !Perception) return;
	UAISenseConfig_Sight* Sight = Cast<UAISenseConfig_Sight>(Perception->GetSenseConfig(UAISense::GetSenseID<UAISense_Sight>()));
	if (!Sight) return;
	if (bOn)
	{
		const float GuardRadius = GetTerritoryStats().GuardSightRadius;
		if (GuardRadius <= Sight->SightRadius) return;
		SavedSightRadius = Sight->SightRadius;
		SavedLoseSightRadius = Sight->LoseSightRadius;
		Sight->SightRadius = GuardRadius;
		Sight->LoseSightRadius = GuardRadius + FMath::Max(0.0f, SavedLoseSightRadius - SavedSightRadius);
	}
	else
	{
		Sight->SightRadius = SavedSightRadius;
		Sight->LoseSightRadius = SavedLoseSightRadius;
	}
	// The base target refresh (every 0.25 s) only keeps targets within this sight: without it, a shooter beyond the
	// normal range is dropped again and again and the attack never gets past its preparation.
	Perception->ConfigureSense(*Sight);
	bGuardSight = bOn;
}

void APDRaiderTerritoryController::TrimOutsideInvestigation(const APDRaiderZone& Zone)
{
	if (bHasAllyAlert && !Zone.ContainsLocation(AllyAlertLocation)) ResetAllyAlertResponse();
	if (HasHitDirectionToInvestigate() && !Zone.ContainsLocation(GetHitDirectionLocation())) ClearHitDirectionInvestigation();
}

void APDRaiderTerritoryController::PauseForTerritoryMove()
{
	if (bPausedForPursuit) return;
	EndSearchSweep();
	EndInvestigationScan();
	StopMovement();
	StateTreeAI->PauseLogic(TEXT("Raider territory response"));
	bPausedForPursuit = true;
}

void APDRaiderTerritoryController::MoveWithinTerritory(const FVector& Goal, float AcceptanceRadius)
{
	const FPDRaiderTerritoryStats& T = GetTerritoryStats();
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now < NextPursuitMove || (PursuitMove.IsValid() && GetCurrentMoveRequestID() == PursuitMove &&
		GetMoveStatus() == EPathFollowingStatus::Moving)) return;
	NextPursuitMove = Now + T.MoveRetrySeconds;
	FAIMoveRequest Request(Goal);
	Request.SetAcceptanceRadius(AcceptanceRadius >= 0.0f ? AcceptanceRadius : T.BoundaryArrivalRadius);
	Request.SetReachTestIncludesAgentRadius(false);
	Request.SetProjectGoalLocation(true);
	Request.SetAllowPartialPath(false);
	TGuardValue<bool> AllowMove(bAllowTerritoryMove, true);
	PursuitMove = MoveTo(Request, nullptr).MoveId;
}

void APDRaiderTerritoryController::UpdateBoundaryGuard(const APDRaiderZone& Zone, APDRangedEnemy& Raider, double Now)
{
	const FPDRaiderTerritoryStats& T = GetTerritoryStats();
	APawn* Attacker = BoundaryAttacker.Get();
	const FVector Here = Raider.GetActorLocation();
	if (!IsCombatCandidate(Attacker) || !Zone.ContainsLocation(Here, T.EdgeTolerance + T.EdgeGiveUpDistance))
	{
		EndBoundaryGuard(Raider, true);
		return;
	}
	// Only a shooter clearly inside turns the guard into a chase (no flipping while he strafes along the boundary).
	if (Zone.ContainsLocation(Attacker->GetActorLocation(), -T.ShooterZoneHysteresis))
	{
		EndBoundaryGuard(Raider, false);
		PursueUnderFire(*Attacker);
		return;
	}
	// Keep guarding while the shooter is in sight, not only after new hits.
	if (BoundaryGuardUntil > 0.0 && CanSeeTarget(*Attacker))
	{
		BoundaryGuardUntil = FMath::Max(BoundaryGuardUntil, Now + T.BoundaryGuardSeconds);
	}
	if (BoundaryGuardUntil > 0.0 && Now >= BoundaryGuardUntil)
	{
		EndBoundaryGuard(Raider, true);
		return;
	}

	PauseForTerritoryMove();
	SetGuardSight(true);
	const FVector Center = Zone.GetActorLocation();
	const float Inset = Raider.GetCapsuleComponent()->GetScaledCapsuleRadius() + T.BoundaryArrivalRadius;
	const float InnerRadius = FMath::Max(0.0f, Zone.GetZoneRadius() - Inset);
	FVector Edge = GetBoundaryEdge(Zone, Raider, *Attacker);

	const UPDRaiderFlameState* Flame = Raider.FindComponentByClass<UPDRaiderFlameState>();
	// Within the tolerance a raider stays put and keeps shooting; only beyond it does it step back inside.
	if (!Zone.ContainsLocation(Here, T.EdgeTolerance) || BoundaryCorrectionUntil > 0.0)
	{
		if (Flame && Flame->IsCommittedAttack()) return;
		// Face the shooter while stepping back, instead of turning around.
		SetFocalPoint(Attacker->GetActorLocation());
		FVector Recovery = Center + (Here - Center).GetSafeNormal2D() * InnerRadius;
		Recovery.Z = Raider.GetNavAgentLocation().Z;
		if (BoundaryCorrectionUntil <= 0.0)
		{
			BoundaryCorrectionUntil = Now + T.EdgeCorrectionSeconds;
			StopMovement();
			PursuitMove = FAIRequestID::InvalidRequest;
			NextPursuitMove = 0.0;
		}
		if (FVector::DistSquared2D(Here, Recovery) > FMath::Square(T.FlameBoundaryArrivalRadius))
		{
			if (Now < BoundaryCorrectionUntil)
			{
				MoveWithinTerritory(Recovery, T.FlameBoundaryArrivalRadius);
				return;
			}
			if (!Zone.ContainsLocation(Here, T.EdgeTolerance))
			{
				EndBoundaryGuard(Raider, true);
				return;
			}
		}
		BoundaryCorrectionUntil = 0.0;
	}

	const UParticleSystemComponent* Muzzle = Flame ? Flame->GetMuzzle() : nullptr;
	const FVector Threat = Attacker->GetActorLocation();
	const bool bRifleGuard = !Flame && BoundaryGuardUntil > 0.0;
	const bool bRifleChangingPosition = bRifleGuard && IsMovingToFirePosition();
	const double RangeSquared = Flame ? FMath::Square(Flame->GetAttackStartRange()) : 0.0;
	const bool bCanFireHere = Muzzle && FVector::DistSquared(Here, Threat) <= RangeSquared &&
		HasFlameLine(Raider, *Attacker, Here + FVector(0, 0, T.FlameBodyProbeHeight)) &&
		HasFlameLine(Raider, *Attacker, Muzzle->GetComponentLocation());
	if (Flame)
	{
		// A verified line to the shooter remains actionable while the boss turns into its sight cone.
		if (!bCanFireHere || GetCurrentTarget() != Attacker) SelectVisibleTarget();
	}
	else if (!bRifleChangingPosition)
	{
		// The rifle keeps the known shooter as its target even when perception misses him (far, out of the sight cone,
		// head hidden): the base target refresh would drop him and stop the attack every update, so no shot is ever fired.
		// Only a closer enemy inside the zone takes priority.
		if (GetCurrentTarget() != Attacker) SelectVisibleTarget();
		else if (FindCloserVisibleInZone(Zone, Raider, *Attacker))
		{
			EndBoundaryGuard(Raider, false);
			RequestTargetRefresh();
			return;
		}
	}
	AActor* Target = GetCurrentTarget();
	if (Target && Target != Attacker && Zone.ContainsLocation(Target->GetActorLocation()) &&
		FVector::DistSquared(Here, Target->GetActorLocation()) < FVector::DistSquared(Here, Attacker->GetActorLocation()))
	{
		EndBoundaryGuard(Raider, false);
		RequestTargetRefresh();
		return;
	}
	float ArrivalRadius = T.BoundaryArrivalRadius;
	bool bSeekingFlameRange = false;
	if (!Flame && BoundaryGuardUntil == 0.0 && PursuitMove.IsValid() &&
		GetCurrentMoveRequestID() == PursuitMove && GetMoveStatus() == EPathFollowingStatus::Moving &&
		FVector::DistSquared2D(Here, LastBoundaryApproachProgress) >= FMath::Square(T.ApproachProgressDistance))
	{
		LastBoundaryApproachProgress = Here;
		BoundaryApproachUntil = Now + T.PursuitSeconds;
	}
	if (Flame)
	{
		// Finish a committed burst and its stationary taunt before choosing another position.
		if (Flame->IsCommittedAttack()) return;
		ArrivalRadius = T.FlameBoundaryArrivalRadius;
		if (bCanFireHere)
		{
			if (PursuitMove.IsValid() && GetCurrentMoveRequestID() == PursuitMove) StopMovement();
			PursuitMove = FAIRequestID::InvalidRequest;
			BoundaryFlameGoal.Reset();
			NextFlamePositionCheck = 0.0;
			CurrentTarget = Target = Attacker;
			Edge = Here;
		}
		else
		{
			const bool bEdgeInRange = FVector::DistSquared(Edge, Threat) <= RangeSquared;
			if (bEdgeInRange && BoundaryRetreatGoal.IsSet() &&
				FVector::DistSquared(Edge, LastCoverThreatLocation) > RangeSquared)
			{
				BoundaryApproachUntil = Now + T.PursuitSeconds;
			}
			if (Now >= NextFlamePositionCheck)
			{
				TOptional<FVector> NewGoal = Muzzle && Now < BoundaryApproachUntil ?
					FindBoundaryFlamePosition(Zone, Raider, *Attacker, Edge, Muzzle->GetComponentLocation() - Here, RangeSquared) :
					TOptional<FVector>();
				// A nearby new spot (the shooter moved a little) keeps the current move instead of re-pathing.
				if (NewGoal.IsSet() && BoundaryFlameGoal.IsSet() &&
					FVector::DistSquared2D(BoundaryFlameGoal.GetValue(), NewGoal.GetValue()) <= FMath::Square(T.FlameGoalRepathDistance))
				{
					NewGoal = BoundaryFlameGoal;
				}
				else if (PursuitMove.IsValid() && BoundaryFlameGoal.IsSet())
				{
					StopMovement();
					PursuitMove = FAIRequestID::InvalidRequest;
					NextPursuitMove = 0.0;
				}
				BoundaryFlameGoal = NewGoal;
				NextFlamePositionCheck = Now + T.CoverCheckInterval;
			}
			bSeekingFlameRange = BoundaryFlameGoal.IsSet() && Now < BoundaryApproachUntil;
			if (!bSeekingFlameRange)
			{
				UpdateBoundaryRetreat(Zone, Raider, *Attacker, Now);
				return;
			}
			Edge = BoundaryFlameGoal.GetValue();
		}
	}
	if (BoundaryRetreatGoal.IsSet())
	{
		// Restore before the combat focus saves the movement settings again.
		SetRetreatFacing(false);
		StandUpFromCover(Raider);
		BoundaryRetreatGoal.Reset();
		BoundaryGuardUntil = 0.0;
		StopMovement();
		PursuitMove = FAIRequestID::InvalidRequest;
		NextPursuitMove = 0.0;
		Raider.SetCoverHold(false);
	}
	if (!Flame && BoundaryGuardUntil == 0.0 && CanSeeTarget(*Attacker))
	{
		// A rifle that can already hit the shooter from here guards from here instead of walking to the boundary first.
		AActor* Previous = GetCurrentTarget();
		CurrentTarget = Attacker;
		if (CanFireFromCurrentPosition()) Edge = Here;
		else CurrentTarget = Previous;
	}
	if ((BoundaryGuardUntil == 0.0 || bSeekingFlameRange) && Now < BoundaryApproachUntil &&
		FVector::DistSquared2D(Edge, Here) > FMath::Square(ArrivalRadius))
	{
		Edge.Z = Raider.GetNavAgentLocation().Z;
		Raider.StopAttack();
		Raider.SetCoverHold(false);
		MoveWithinTerritory(Edge, ArrivalRadius);
		return;
	}
	if (BoundaryGuardUntil == 0.0)
	{
		StopMovement();
		ResetCombatCover();
		BoundaryGuardUntil = Now + T.BoundaryGuardSeconds;
		UE_LOG(LogPDRaiderTerritory, Verbose, TEXT("%s guards the boundary"), *GetName());
	}
	Raider.SetCoverHold(false);
	if (!Flame)
	{
		// The shooter is already known from the hit or near impact. Perception
		// can miss a shooter at the far side of the camp while the pawn turns.
		Target = Attacker;
		FocusOnTarget(*Attacker);
		if (IsMovingToFirePosition()) return;
		if (!CanFireFromCurrentPosition())
		{
			TGuardValue<bool> AllowMove(bAllowTerritoryMove, true);
			TryMoveToFirePosition();
			return;
		}
	}
	if (Target && IsHostile(Target))
	{
		FocusOnTarget(*Target);
		if (Raider.GetAttackTarget() != Target) Raider.StartAttack(Target);
	}
	else
	{
		EndCombatFocus();
		SetFocalPoint(Attacker->GetActorLocation());
	}
}

TOptional<FVector> APDRaiderTerritoryController::FindBoundaryFlamePosition(const APDRaiderZone& Zone,
	const APDRangedEnemy& Raider, const APawn& Attacker, const FVector& Edge, const FVector& MuzzleOffset, double RangeSquared) const
{
	const FPDRaiderTerritoryStats& T = GetTerritoryStats();
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Nav) return {};
	const FVector Feet = Raider.GetNavAgentLocation();
	const FVector Center = Zone.GetActorLocation();
	const FVector Threat = Attacker.GetActorLocation();
	const float CapsuleRadius = Raider.GetCapsuleComponent()->GetScaledCapsuleRadius();
	// The boundary spot first, then alternating sides: 0, +step, -step, +2 step, ...
	TArray<float, TInlineAllocator<13>> Angles = {0.0f};
	for (int32 Step = 1; Step <= T.FlankSteps; ++Step)
	{
		Angles.Add(T.FlankAngleStep * Step);
		Angles.Add(-T.FlankAngleStep * Step);
	}
	for (const float Angle : Angles)
	{
		FVector Candidate = Center + (Edge - Center).RotateAngleAxis(Angle, FVector::UpVector);
		Candidate.Z = Feet.Z;
		FNavLocation Goal;
		if (!Nav->ProjectPointToNavigation(Candidate, Goal, T.NavProjectionExtent) ||
			!Zone.ContainsLocation(Goal.Location, -CapsuleRadius)) continue;
		const FVector Body = Goal.Location + (Raider.GetActorLocation() - Feet);
		if (FVector::DistSquared(Body, Threat) > RangeSquared ||
			FVector::DistSquared2D(Goal.Location, Feet) <= FMath::Square(T.FlameBoundaryArrivalRadius) ||
			!HasFlameLine(Raider, Attacker, Body + FVector(0, 0, T.FlameBodyProbeHeight)) ||
			!HasFlameLine(Raider, Attacker, Body + MuzzleOffset)) continue;

		// The start point is where the boss already stands (possibly just past the boundary within the tolerance).
		if (PathStaysInZone(UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), Feet, Goal.Location, GetPawn()), Zone))
		{
			return Goal.Location;
		}
	}
	return {};
}

TOptional<FVector> APDRaiderTerritoryController::FindBoundaryCover(const APDRaiderZone& Zone, const APDRangedEnemy& Raider,
	const APawn& Attacker, const FVector& ThreatEye, EPDAICoverPosture& OutPosture) const
{
	const FPDRaiderTerritoryStats& T = GetTerritoryStats();
	const FVector Feet = Raider.GetNavAgentLocation();
	const FVector Threat = Attacker.GetActorLocation();
	// Standing if that hides the whole body, otherwise crouching behind a low obstacle.
	const auto HiddenPosture = [&](const FVector& At, EPDAICoverPosture& Posture)
	{
		if (IsHiddenAt(Raider, Attacker, At, ThreatEye, Raider.GetCoverHalfHeight(EPDAICoverPosture::Standing), T.HeadHeightRatio) &&
			Raider.CanOccupyCoverPosture(At, EPDAICoverPosture::Standing))
		{
			Posture = EPDAICoverPosture::Standing;
			return true;
		}
		if (T.bAllowCrouchCover &&
			IsHiddenAt(Raider, Attacker, At, ThreatEye, Raider.GetCoverHalfHeight(EPDAICoverPosture::Crouching), T.HeadHeightRatio) &&
			Raider.CanOccupyCoverPosture(At, EPDAICoverPosture::Crouching))
		{
			Posture = EPDAICoverPosture::Crouching;
			return true;
		}
		return false;
	};
	if (HiddenPosture(Feet, OutPosture)) return Feet;

	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	const float CapsuleRadius = Raider.GetCapsuleComponent()->GetScaledCapsuleRadius();
	const auto FindReachableCover = [&](const FVector& Candidate, FVector& OutGoal)
	{
		FNavLocation Goal;
		EPDAICoverPosture Posture = EPDAICoverPosture::Standing;
		if (!Nav || !Nav->ProjectPointToNavigation(Candidate, Goal, T.NavProjectionExtent) ||
			!Zone.ContainsLocation(Goal.Location, -CapsuleRadius) || !HiddenPosture(Goal.Location, Posture)) return false;

		if (!PathStaysInZone(UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), Feet, Goal.Location, GetPawn()), Zone)) return false;
		OutGoal = Goal.Location;
		OutPosture = Posture;
		return true;
	};

	FVector Goal;
	// 1) The far side of nearby obstacles from the shooter (middle and both ends of that face), nearest first.
	TArray<FOverlapResult> Overlaps;
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	GetWorld()->OverlapMultiByObjectType(Overlaps, Feet, FQuat::Identity, Objects,
		FCollisionShape::MakeSphere(T.CoverSearchRadius), FCollisionQueryParams(SCENE_QUERY_STAT(RaiderCoverObstacles), false, &Raider));
	const float CrouchTop = Raider.GetCoverHalfHeight(EPDAICoverPosture::Crouching) * T.HeadHeightRatio;
	TSet<TPair<const UPrimitiveComponent*, int32>> Seen;
	TArray<FVector> Candidates;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		const UPrimitiveComponent* Obstacle = Overlap.GetComponent();
		if (!Obstacle || Obstacle->GetCollisionResponseToChannel(PDCollisionChannel::Weapon) != ECR_Block) continue;
		// Instanced meshes (crates, walls placed as instances) are one component: use each instance's own bounds.
		const UInstancedStaticMeshComponent* Instances = Cast<UInstancedStaticMeshComponent>(Obstacle);
		const int32 Item = Instances && Overlap.ItemIndex != INDEX_NONE ? Overlap.ItemIndex : INDEX_NONE;
		const TPair<const UPrimitiveComponent*, int32> Key(Obstacle, Item);
		if (Seen.Contains(Key)) continue;
		Seen.Add(Key);
		FVector Origin = Obstacle->Bounds.Origin;
		FVector Extent = Obstacle->Bounds.BoxExtent;
		FTransform InstanceTransform;
		if (Item != INDEX_NONE && Instances->GetStaticMesh() && Instances->GetInstanceTransform(Item, InstanceTransform, true))
		{
			const FBox Box = Instances->GetStaticMesh()->GetBoundingBox().TransformBy(InstanceTransform);
			Origin = Box.GetCenter();
			Extent = Box.GetExtent();
		}
		// Skip the ground, very large pieces, and anything too low to hide behind or above head height.
		if (Extent.X > T.MaxObstacleExtent || Extent.Y > T.MaxObstacleExtent || Origin.Z + Extent.Z < Feet.Z + CrouchTop ||
			Origin.Z - Extent.Z > Feet.Z + T.MaxObstacleBottomHeight || !Zone.ContainsLocation(Origin, T.CoverEdgeMargin + CapsuleRadius)) continue;
		const FVector Away = (Origin - Threat).GetSafeNormal2D();
		if (Away.IsNearlyZero()) continue;
		const FVector Side(-Away.Y, Away.X, 0.0f);
		const float Depth = FMath::Abs(Extent.X * Away.X) + FMath::Abs(Extent.Y * Away.Y);
		const float Width = FMath::Abs(Extent.X * Side.X) + FMath::Abs(Extent.Y * Side.Y);
		FVector Behind = Origin + Away * (Depth + CapsuleRadius + T.CoverEdgeMargin);
		Behind.Z = Feet.Z;
		Candidates.Add(Behind);
		if (Width > CapsuleRadius * 2.0f)
		{
			Candidates.Add(Behind + Side * (Width - CapsuleRadius));
			Candidates.Add(Behind - Side * (Width - CapsuleRadius));
		}
	}
	Candidates.Sort([&Feet](const FVector& A, const FVector& B) { return FVector::DistSquared2D(A, Feet) < FVector::DistSquared2D(B, Feet); });
	for (int32 Index = 0; Index < FMath::Min(Candidates.Num(), T.MaxCoverCandidates); ++Index)
	{
		if (FindReachableCover(Candidates[Index], Goal)) return Goal;
	}
	// 2) The raider's own cover point, 3) open spots away from the shooter.
	if (const APDAICoverPoint* CoverPoint = Raider.GetCoverPoint();
		CoverPoint && FindReachableCover(CoverPoint->GetHideLocation(), Goal))
	{
		return Goal;
	}
	const FVector Away = (Feet - Attacker.GetActorLocation()).GetSafeNormal2D(UE_SMALL_NUMBER, Raider.GetActorForwardVector());
	for (const float Distance : T.CoverSearchDistances)
	{
		for (const float Angle : {0.0f, 45.0f, -45.0f, 90.0f, -90.0f, 135.0f, -135.0f, 180.0f})
		{
			if (FindReachableCover(Feet + Away.RotateAngleAxis(Angle, FVector::UpVector) * Distance, Goal)) return Goal;
		}
	}
	return {};
}

void APDRaiderTerritoryController::UpdateBoundaryRetreat(const APDRaiderZone& Zone, APDRangedEnemy& Raider,
	const APawn& Attacker, double Now)
{
	const FPDRaiderTerritoryStats& T = GetTerritoryStats();
	// StopAttack also stands the raider up, so only call it while an attack is running (or the crouch never sticks).
	if (Raider.GetAttackTarget()) Raider.StopAttack();
	Raider.SetCoverHold(true);
	EndCombatFocus();
	SetFocalPoint(Attacker.GetActorLocation());
	// Fall back and hold while watching the shooter, instead of standing sideways.
	SetRetreatFacing(true);
	FVector ThreatEye;
	FRotator ThreatView;
	PDViewPoint::GetActorViewPoint(Attacker, ThreatEye, ThreatView);
	if (!BoundaryRetreatGoal.IsSet() || Now >= NextBoundaryCoverCheck)
	{
		const FVector Feet = Raider.GetNavAgentLocation();
		const FVector Threat = Attacker.GetActorLocation();
		const bool bThreatMoved = FVector::DistSquared(LastCoverThreatLocation, Threat) > FMath::Square(T.CoverRecheckDistance);
		const FVector PreviousGoal = BoundaryRetreatGoal.Get(Feet);
		const FVector CheckAt = FVector::DistSquared2D(PreviousGoal, Feet) <= FMath::Square(T.RetreatArrivalRadius) ? Feet : PreviousGoal;
		if (!bRetreatGoalProvidesCover || !BoundaryRetreatGoal.IsSet() || bThreatMoved ||
			!IsHiddenAt(Raider, Attacker, CheckAt, ThreatEye, Raider.GetCoverHalfHeight(BoundaryRetreatPosture), T.HeadHeightRatio))
		{
			LastCoverThreatLocation = Threat;
			BoundaryRetreatPosture = EPDAICoverPosture::Standing;
			const TOptional<FVector> CoverGoal = FindBoundaryCover(Zone, Raider, Attacker, ThreatEye, BoundaryRetreatPosture);
			bRetreatGoalProvidesCover = CoverGoal.IsSet();
			UE_LOG(LogPDRaiderTerritory, Verbose, TEXT("%s cover %s at %s (%s)"), *GetName(), CoverGoal.IsSet() ? TEXT("found") : TEXT("none"),
				*CoverGoal.Get(Feet).ToCompactString(),
				BoundaryRetreatPosture == EPDAICoverPosture::Crouching ? TEXT("crouch") : TEXT("stand"));
			FVector Home;
			const bool bHasHome = Zone.GetHomeForPawn(&Raider, Home) && Zone.ContainsLocation(Home);
			const FVector Goal = CoverGoal.Get(bHasHome ? Home : Feet);
			if (!BoundaryRetreatGoal.IsSet() || FVector::DistSquared(Goal, PreviousGoal) > 1.0)
			{
				BoundaryRetreatGoal = Goal;
				BoundaryRetreatUntil = Now + T.CoverRetreatSeconds;
				StopMovement();
				PursuitMove = FAIRequestID::InvalidRequest;
				NextPursuitMove = 0.0;
			}
		}
		NextBoundaryCoverCheck = Now + (bRetreatGoalProvidesCover ? T.CoverCheckInterval : T.UncoveredRetryInterval);
	}
	// Path following can stop a little short of the spot (obstacle edge, nav projection); once it stopped nearby, it arrived.
	const double GoalDistanceSquared = FVector::DistSquared2D(BoundaryRetreatGoal.GetValue(), Raider.GetActorLocation());
	const bool bArrived = GoalDistanceSquared <= FMath::Square(T.RetreatArrivalRadius) ||
		(GetMoveStatus() != EPathFollowingStatus::Moving && GoalDistanceSquared <= FMath::Square(T.RetreatArrivalRadius + T.RetreatStopSlack));
	if (!bArrived)
	{
		StandUpFromCover(Raider);
		if (Now < BoundaryRetreatUntil)
		{
			// Run there standing, then take the cover posture.
			MoveWithinTerritory(BoundaryRetreatGoal.GetValue(), T.RetreatArrivalRadius);
			return;
		}
		// Ran out of time short of the spot (blocked, pushed away): do not crouch in the open, look for cover again from here.
		StopMovement();
		BoundaryRetreatGoal.Reset();
		NextBoundaryCoverCheck = 0.0;
		if (BoundaryGuardUntil <= 0.0) BoundaryGuardUntil = Now + T.BoundaryGuardSeconds;
		return;
	}
	StopMovement();
	// Crouch only where crouching really hides the boss now (the spot it reached, not the one it aimed for).
	if (bRetreatGoalProvidesCover && BoundaryRetreatPosture == EPDAICoverPosture::Crouching && !bCoverCrouched &&
		IsHiddenAt(Raider, Attacker, Raider.GetNavAgentLocation(), ThreatEye,
			Raider.GetCoverHalfHeight(EPDAICoverPosture::Crouching), T.HeadHeightRatio))
	{
		Raider.RequestCoverPosture(EPDAICoverPosture::Crouching);
		bCoverCrouched = true;
		UE_LOG(LogPDRaiderTerritory, Verbose, TEXT("%s crouches behind cover"), *GetName());
	}
	if (BoundaryGuardUntil <= 0.0) BoundaryGuardUntil = Now + T.BoundaryGuardSeconds;
}

void APDRaiderTerritoryController::EndBoundaryGuard(APDRangedEnemy& Raider, bool bReturn)
{
	const FPDRaiderTerritoryStats& T = GetTerritoryStats();
	SetRetreatFacing(false);
	SetGuardSight(false);
	StandUpFromCover(Raider);
	BoundaryAttacker.Reset();
	BoundaryFlameGoal.Reset();
	NextFlamePositionCheck = 0.0;
	BoundaryCorrectionUntil = 0.0;
	BoundaryRetreatGoal.Reset();
	BoundaryApproachUntil = BoundaryGuardUntil = 0.0;
	ReturnHomeUntil = bReturn ? GetWorld()->GetTimeSeconds() + T.ReturnHomeSeconds : 0.0;
	LastHomeReturnProgress = Raider.GetActorLocation();
	if (!bPausedForPursuit) return;
	StopMovement();
	PursuitMove = FAIRequestID::InvalidRequest;
	NextPursuitMove = 0.0;
	CurrentTarget = nullptr;
	Raider.StopAttack();
	Raider.SetCoverHold(false);
	EndCombatFocus();
	ClearFocus(EAIFocusPriority::Gameplay);
	ClearHitDirectionInvestigation();
	ClearLastSeenInvestigation();
	ClearInvestigateNoise();
	if (!bReturn) FinishPursuit();
}

void APDRaiderTerritoryController::FinishPursuit()
{
	if (!bPausedForPursuit) return;
	const UPathFollowingComponent* Following = GetPathFollowingComponent();
	if (PursuitMove.IsValid() && Following && Following->GetCurrentRequestId() == PursuitMove) StopMovement();
	PursuitMove = FAIRequestID::InvalidRequest;
	NextPursuitMove = 0.0;
	bPausedForPursuit = false;
	StateTreeAI->ResumeLogic(TEXT("Raider pursuit ended"));
	OnDecisionChanged.Broadcast();
}
