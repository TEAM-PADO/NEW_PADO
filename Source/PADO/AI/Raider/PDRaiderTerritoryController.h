#pragma once

#include "PADO/AI/RangedEnemy/PDRangedEnemyController.h"
#include "PADO/AI/RangedEnemy/PDAICoverTypes.h"
#include "PDRaiderTerritoryController.generated.h"

class APDRaiderZone;
class APDRangedEnemy;
class UPDRaiderStatsData;
struct FPDRaiderTerritoryStats;

UCLASS()
class PADO_API APDRaiderTerritoryController : public APDRangedEnemyController
{
	GENERATED_BODY()

public:
	static bool IsRaiderPawn(const AActor* Actor);
	void PursueUnderFire(APawn& Shooter);
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;
	virtual bool IsHostile_Implementation(AActor* Candidate) const override;
	virtual FPathFollowingRequestResult MoveTo(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr* OutPath) override;
	/** The outside shooter this raider is guarding the boundary against, if any. */
	APawn* GetBoundaryAttacker() const { return BoundaryAttacker.Get(); }
	/** Ends a reaction run and restores the normal move speed (before the base move speed is changed elsewhere). */
	void StopReactionRun();
	/** True the first time it is asked during a boundary guard (the boss shouts for backup once per guard, whoever shoots).
	 *  Always true when not guarding, leaving only the shout cooldown. */
	bool ClaimBackupShout(const APawn& Shooter);

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDRaiderTerritoryTest;
	friend class FPDRaiderBoundaryTest;
#endif
	UFUNCTION()
	void HandleTerritoryPerception(AActor* Actor, FAIStimulus Stimulus);
	UFUNCTION()
	void HandleRaiderDamaged(AActor* DamageSource, float Damage);

	APDRaiderZone* GetZone() const;
	/** Territory tuning from the raider's stats data asset (defaults when the raider has none). */
	const FPDRaiderTerritoryStats& GetTerritoryStats() const;
	/** The boundary spot for this raider against Attacker, spread apart from other raiders guarding against the same shooter. */
	FVector GetBoundaryEdge(const APDRaiderZone& Zone, const APDRangedEnemy& Raider, const APawn& Attacker) const;
	bool CanSeeTarget(const AActor& Target) const;
	/** Makes Target the combat target and turns the body toward it, also when already fighting someone else. */
	void FocusOnTarget(AActor& Target);
	/** While the boss falls back from an outside shooter, keep the body facing the shooter; restore when it ends. */
	void SetRetreatFacing(bool bFaceFocus);
	/** Runs while reacting to a hit or a gunshot (see ReactionMoveSpeed), walks again otherwise. */
	void UpdateReactionRun();
	void UpdateTerritory();
	void UpdatePursuit();
	/** The chase cannot reach Shooter: hand back to normal combat and do not chase that shooter for a while. */
	void BlockPursuit(APawn& Shooter, double Now);
	void FinishPursuit();
	/** A visible hostile inside the zone that is closer than Attacker, without changing the current target. */
	AActor* FindCloserVisibleInZone(const APDRaiderZone& Zone, const APDRangedEnemy& Raider, const APawn& Attacker) const;
	/** Forgets ally alerts and hit directions that point outside the zone (they would only lead to failed moves). */
	void TrimOutsideInvestigation(const APDRaiderZone& Zone);
	/** Widens the sight while guarding the boundary (see GuardSightRadius) and restores it afterwards. */
	void SetGuardSight(bool bOn);
	void PauseForTerritoryMove();
	void UpdateBoundaryGuard(const APDRaiderZone& Zone, APDRangedEnemy& Raider, double Now);
	void UpdateBoundaryRetreat(const APDRaiderZone& Zone, APDRangedEnemy& Raider, const APawn& Attacker, double Now);
	/** A reachable spot inside the zone hidden from the shooter, and whether hiding there needs crouching. */
	TOptional<FVector> FindBoundaryCover(const APDRaiderZone& Zone, const APDRangedEnemy& Raider,
		const APawn& Attacker, const FVector& ThreatEye, EPDAICoverPosture& OutPosture) const;
	/** Stands up if the boundary retreat made the raider crouch behind cover. */
	void StandUpFromCover(APDRangedEnemy& Raider);
	TOptional<FVector> FindBoundaryFlamePosition(const APDRaiderZone& Zone, const APDRangedEnemy& Raider,
		const APawn& Attacker, const FVector& Edge, const FVector& MuzzleOffset, double RangeSquared) const;
	bool UpdateHomeReturn(const APDRaiderZone& Zone, const APDRangedEnemy& Raider, double Now);
	void EndBoundaryGuard(APDRangedEnemy& Raider, bool bReturn);
	/** AcceptanceRadius below 0 = the boundary arrival radius from the stats. */
	void MoveWithinTerritory(const FVector& Goal, float AcceptanceRadius = -1.0f);

	mutable TWeakObjectPtr<APDRaiderZone> ZoneCache;
	mutable TWeakObjectPtr<const UPDRaiderStatsData> StatsCache;
	mutable bool bStatsCached = false;
	TWeakObjectPtr<APawn> PursuitBlockedTarget;
	double PursuitBlockedUntil = 0.0;
	FVector LastPursuitProgress = FVector::ZeroVector;
	double LastPursuitProgressTime = 0.0;
	/** Last hit or nearby impact from the boundary attacker (another shooter may take over once it has been quiet). */
	double LastBoundaryAttackTime = 0.0;
	bool bGuardSight = false;
	float SavedSightRadius = 0.0f;
	float SavedLoseSightRadius = 0.0f;
	FTimerHandle TerritoryTimer;
	TWeakObjectPtr<APawn> PursuitTarget;
	double PursuitUntil = 0.0;
	double NextPursuitMove = 0.0;
	FAIRequestID PursuitMove;
	bool bPausedForPursuit = false;
	TWeakObjectPtr<APawn> BoundaryAttacker;
	double BoundaryApproachUntil = 0.0;
	FVector LastBoundaryApproachProgress = FVector::ZeroVector;
	double BoundaryGuardUntil = 0.0;
	TOptional<FVector> BoundaryFlameGoal;
	double NextFlamePositionCheck = 0.0;
	double BoundaryCorrectionUntil = 0.0;
	TOptional<FVector> BoundaryRetreatGoal;
	double BoundaryRetreatUntil = 0.0;
	double NextBoundaryCoverCheck = 0.0;
	FVector LastCoverThreatLocation = FVector::ZeroVector;
	bool bRetreatGoalProvidesCover = false;
	double ReturnHomeUntil = 0.0;
	FVector LastHomeReturnProgress = FVector::ZeroVector;
	bool bAllowTerritoryMove = false;
	/** A gunshot heard inside the zone is being checked (runs until the noise is cleared or a fight starts). */
	bool bHeardGunshot = false;
	bool bReactionRunning = false;
	/** Move speed attribute base before the reaction run raised it. */
	float SavedMoveSpeedBase = 0.0f;
	bool bRetreatFacing = false;
	EPDAICoverPosture BoundaryRetreatPosture = EPDAICoverPosture::Standing;
	bool bCoverCrouched = false;
	/** The backup shout was already used for the current boundary guard. */
	bool bBackupShouted = false;
	bool bSavedOrientRotationToMovement = true;
	bool bSavedUseControllerDesiredRotation = false;
};
