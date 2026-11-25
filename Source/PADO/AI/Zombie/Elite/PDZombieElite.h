#pragma once

#include "CoreMinimal.h"
#include "AI/PDStartingPartyHealth.h"
#include "AI/Zombie/PDZombie.h"
#include "PDZombieElite.generated.h"

class UPDZombieThrownComponent;

class UAnimInstance;
class UAnimMontage;
class UCapsuleComponent;

/** Seek: walking to a normal zombie (called over, or run to for a high target; no clip); the rest play the Rampage
 *  pickup/hold/toss clips. Reposition: no longer used (kept so the replicated values stay the same).
 *  Standoff: the target stands higher than its melee reaches; wait at throwing distance instead of under it.
 *  Carry: walking with a grabbed zombie toward the target (or, for a high target, toward a spot it can be thrown from),
 *  body facing the target, legs on the four-way carry blend space; it throws on the way (CarryToss).
 *  MeleeApproach: stuck below a target it could hit from the closest walkable spot: step there, then swing.
 *  CarryToss: throwing while it walks (toss clip on the upper body only). */
UENUM(BlueprintType)
enum class EPDZombieElitePhase : uint8 { Idle, Seek, Pickup, Hold, Toss, Recovery, Reposition, Standoff, Carry, MeleeApproach, CarryToss };

/** Prototype elite. Uses ordinary zombie chase/melee and borrows a living normal zombie for a throw. */
UCLASS()
class PADO_API APDZombieElite : public APDZombie
{
    GENERATED_BODY()
public:
    explicit APDZombieElite(const FObjectInitializer& ObjectInitializer);
    /** Grab a normal zombie already within GrabRadius in front and throw it at Target. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="PADO|Zombie|Elite")
    bool TryThrowZombie(AActor* Target);
    /** No zombie close enough: call the nearest one within SeekRadius over and walk to it, then grab and throw. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="PADO|Zombie|Elite")
    bool TrySeekZombie(AActor* Target);
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="PADO|Zombie|Elite")
    void CancelZombieThrow();
    UFUNCTION(BlueprintPure, Category="PADO|Zombie|Elite")
    EPDZombieElitePhase GetElitePhase() const { return Phase; }
    UFUNCTION(BlueprintPure, Category="PADO|Zombie|Elite")
    APDZombie* GetHeldZombie() const { return HeldZombie; }

    // Values the thrown zombie reads from its carrier (all editable on the elite BP).
    UAnimSequence* GetThrownFlightAnimation() const { return ThrownFlightAnimation; }
    UAnimSequence* GetThrownGetUpAnimation() const { return ThrownGetUpAnimation; }
    float GetThrownGetUpPlayRate() const { return ThrownGetUpPlayRate; }
    float GetThrownSettleSeconds() const { return ThrownSettleSeconds; }
    float GetThrownGetUpBlendSeconds() const { return ThrownGetUpBlendSeconds; }
    float GetThrownPullSeconds() const { return ThrownPullSeconds; }
    float GetThrownResumeLeadSeconds() const { return ThrownResumeLeadSeconds; }
    float GetThrownLyingWaistHeight() const { return ThrownLyingWaistHeight; }
    float GetThrownMaxSpinDegreesPerSecond() const { return ThrownMaxSpinDegreesPerSecond; }
    float GetThrownLandingSlideScale() const { return ThrownLandingSlideScale; }
    float GetThrownLandingSlideDeceleration() const { return ThrownLandingSlideDeceleration; }
    float GetThrownStruggleSpeed() const { return ThrownStruggleSpeed; }
    float GetThrownStruggleInterval() const { return ThrownStruggleInterval; }
    /** Seconds a thrown zombie stays down after landing: settle on the ground, blend into the get-up clip, play it. */
    float GetThrownRecoverySeconds() const;
    /** The zombie in hand lets go by itself after this long without a hold confirmation from the elite. */
    float GetHeldHeartbeatTimeoutSeconds() const { return HeldHeartbeatTimeoutSeconds; }
    /** Zombie in hand (pickup to toss): the anim instance switches the legs to the carry blend space. */
    virtual bool IsCarryingZombie() const override;
    /** Yaw to face while carrying: the target, unless walking away from it (more than AwayDegrees off), then the way it
     *  walks. bForceTarget (throwing) always faces the target. */
    static float ComputeCarryFacingYaw(const FVector& Velocity, const FVector& ToTarget, float CurrentYaw, bool bForceTarget,
        float AwayDegrees = 110.0f);
    /** Launch velocity at AngleDegrees above the horizontal that passes through End, and the flight time to it.
     *  False if no such arc (End too high for the angle, or straight above/below). */
    static bool ComputeAngledThrowVelocity(const FVector& Start, const FVector& End, float AngleDegrees, float Gravity,
        FVector& OutVelocity, float& OutSeconds);
    /** Aim point leading a moving target: TargetPoint + its ground velocity x FlightSeconds x LeadScale (at most MaxLead),
     *  then Beyond farther along the horizontal line from From. */
    static FVector ComputeLeadAim(const FVector& TargetPoint, const FVector& TargetVelocity, float FlightSeconds, float LeadScale,
        float MaxLead, float Beyond, const FVector& From);
protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
    virtual float GetStatsHealthMultiplier() const override { return PartyHealth.GetMultiplier(); }

    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Health", meta=(DisplayName="Starting Party Health Multipliers"))
    FPDPartyHealthMultipliers PartyHealthMultipliers;

    // ── Throw ──
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite") TObjectPtr<UAnimSequence> PickupAnimation;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite") TObjectPtr<UAnimSequence> HoldAnimation;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite") TObjectPtr<UAnimSequence> TossAnimation;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite") TSubclassOf<APDZombie> ThrowableZombieClass;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.1", Units="s")) float PickupSeconds = 1.13f;
    /** Pickup time when the hand is down at the zombie (Rip clip: hand low 0.26~0.62 s, lifts after). The zombie is
     *  pulled into the hand from here instead of appearing in it when the pickup ends. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.0", Units="s")) float GrabSeconds = 0.3f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.1", Units="s")) float HoldSeconds = 0.5f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.05", Units="s")) float ReleaseSeconds = 0.43f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.1", Units="s")) float TossSeconds = 0.87f;
    /** Wait before the next zombie throw at a target on its own level (HighTargetThrowCooldown for one up high). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.0", Units="s")) float ThrowCooldown = 4.5f;
    /** Stands this long after a standing throw before going on (the toss has eased into the idle by then). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.0", Units="s")) float RecoverySeconds = 0.3f;
    /** The standing toss eases into the idle over its last this-many seconds (its follow-through). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.0", Units="s")) float TossBlendOutSeconds = 0.3f;
    /** Turning speed while standing (holding before a standing throw, waiting at a throwing spot). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="10.0", Units="deg")) float StandingTurnRateDegrees = 120.0f;
    /** A zombie this close (actor distance) in front can be grabbed right away. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.0", Units="cm")) float GrabRadius = 300.0f;
    /** Half angle in front of the elite where a zombie can be grabbed. Behind it would be pulled through the body. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.0", ClampMax="180.0", Units="deg")) float GrabConeDegrees = 75.0f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.0", Units="cm")) float MinimumThrowRange = 450.0f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.0", Units="cm")) float MaximumThrowRange = 2000.0f;
    /** Fastest launch speed: an arc that would need more is not used (long throws then take the steeper angle). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="1.0", Units="cm/s")) float ZombieThrowSpeed = 2200.0f;
    /** Launch angle above the horizontal for the thrown zombie's arc; if blocked it tries this +/- ThrowArcAngleStep. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Aim", meta=(ClampMin="5.0", ClampMax="80.0", Units="deg")) float ThrowArcAngleDegrees = 30.0f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Aim", meta=(ClampMin="0.0", ClampMax="40.0", Units="deg")) float ThrowArcAngleStep = 12.0f;
    /** Steep angle, only standing at a throwing spot under a high target when the others are blocked. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Aim", meta=(ClampMin="5.0", ClampMax="85.0", Units="deg")) float ThrowHighArcAngleDegrees = 55.0f;
    /** Aim this high above the target's middle (torso), so the zombie reaches a player standing on the landing surface. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Aim", meta=(Units="cm")) float ThrowAimHeight = 30.0f;
    /** Leads a walking target: aims where its current velocity takes it over the flight time x this (0 aims at it). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Aim", meta=(ClampMin="0.0", ClampMax="2.0")) float ThrowLeadScale = 1.0f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Aim", meta=(ClampMin="0.0", Units="cm")) float ThrowLeadMaxDistance = 400.0f;
    /** ...and this much farther along the throw (a little behind the player, so a short arc still reaches it). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Aim", meta=(ClampMin="0.0", Units="cm")) float ThrowAimBeyond = 50.0f;
    /** A target standing on something (feet 40 cm or more above the elite's): no throw from closer than this (horizontal);
     *  right under a crate or a narrow wall the zombie only hits the edge or barely leaves the hand. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Aim", meta=(ClampMin="0.0", Units="cm")) float RaisedTargetMinThrowDistance = 500.0f;
    /** Throwing hand at the release relative to the body center (X toward the target, Y right, Z up; the elite's size).
     *  Used to check a throw before it starts; the release itself checks from the actual hand. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Aim") FVector ReleaseHandOffset = FVector(96.0, 40.0, 92.0);
    /** A throw found blocked at the release: the next throwing spot is at least this far from there. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Aim", meta=(ClampMin="0.0", Units="cm")) float BlockedSpotAvoidRadius = 250.0f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite", meta=(ClampMin="0.0")) float ZombieImpactDamage = 25.0f;

    // ── Seek (call a nearby zombie over, walk to it) ──
    /** Normal zombies within this distance can be called over when none is within GrabRadius. 0 turns seeking off. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Seek", meta=(ClampMin="0.0", Units="cm")) float SeekRadius = 1000.0f;
    /** Give up if the two have not met by then (the called zombie goes back to what it was doing). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Seek", meta=(ClampMin="0.5", Units="s")) float SeekGiveUpSeconds = 3.5f;
    /** Wait this long before calling another zombie after a seek was given up. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Seek", meta=(ClampMin="0.0", Units="s")) float SeekCooldown = 2.0f;
    /** Going to a zombie: slows to FetchApproachSpeed this far before the grab distance (no dead stop from a run). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Seek", meta=(ClampMin="0.0", Units="cm")) float FetchSlowDownDistance = 250.0f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Seek", meta=(ClampMin="10.0", Units="cm/s")) float FetchApproachSpeed = 200.0f;
    /** Turning to the zombie before picking it up. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Seek", meta=(ClampMin="10.0", Units="deg")) float PickupTurnRateDegrees = 240.0f;
    /** Starts the pickup only facing the zombie this closely (the pickup clip plants the feet; turning during it slid them). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Seek", meta=(ClampMin="0.0", ClampMax="90.0", Units="deg")) float PickupStartFacingDegrees = 25.0f;

    // ── High target (stands on something its melee cannot reach from the ground, e.g. a crate or a roof) ──
    /** Waits on a ring this far from the target (horizontal) where a zombie can be thrown up in an arc. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Unreachable", meta=(ClampMin="100.0", Units="cm")) float StandoffMinDistance = 600.0f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Unreachable", meta=(ClampMin="100.0", Units="cm")) float StandoffMaxDistance = 1000.0f;
    /** It runs to the nearest normal zombie within this distance, grabs it and carries it to a throwing spot. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Unreachable", meta=(ClampMin="0.0", Units="cm")) float FetchRadius = 2000.0f;
    /** Walking speed with a zombie in hand (chasing the target or going to a throwing spot). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="50.0", Units="cm/s")) float CarrySpeed = 400.0f;
    /** Throw while walking (the toss on the upper body over the carry walk). Off: stops, then throws standing (full-body
     *  toss) — the toss on the move looked unsteady. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry") bool bThrowOnTheMove = false;
    /** Standing throw: waits at most this long for the elite to brake to a stop before throwing. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="s", EditCondition="!bThrowOnTheMove")) float CarryStopSeconds = 0.6f;
    /** Share of CarrySpeed it keeps while throwing on the move. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", ClampMax="1.0")) float CarryTossSpeedScale = 0.75f;
    /** How fast the body turns toward the target while carrying. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="30.0", Units="deg")) float CarryTurnRateDegrees = 300.0f;
    /** Walks at least this long with the zombie before throwing it (pickup flows into the walk, then the throw). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="s")) float CarryTossDelaySeconds = 0.35f;
    /** Starts a throw on the move only while facing the target within this angle. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", ClampMax="90.0", Units="deg")) float CarryTossFacingDegrees = 30.0f;
    /** Chasing a target on its own level with a zombie in hand: stops coming closer at this distance. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="cm")) float CarryChaseDistance = 700.0f;
    /** Throws on the move only from this close: farther away it keeps coming with the zombie (MaximumThrowRange still
     *  applies to a throw standing at a throwing spot). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="cm")) float CarryTossMaxRange = 1400.0f;
    /** Closest a target on its own level is thrown at from the carry (the lower of this and MinimumThrowRange). Closer, the
     *  zombie barely leaves the hand: it counts as blocked and the elite steps back to a throwing spot. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="cm")) float CarryCloseThrowRange = 450.0f;
    /** Standing this long under a target up on something without starting a swing, it goes for a zombie to throw. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Unreachable", meta=(ClampMin="0.2", Units="s")) float StuckMeleeSeconds = 1.0f;
    /** Wait before the next zombie throw at a target melee cannot reach (ThrowCooldown is for targets on its own level). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Unreachable", meta=(ClampMin="0.0", Units="s")) float HighTargetThrowCooldown = 1.0f;
    /** Lost sight of a high target (behind the roof edge): keeps throwing at where it was for this long. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Unreachable", meta=(ClampMin="0.0", Units="s")) float ElevatedTargetMemorySeconds = 4.0f;
    /** No throw on the way by then: at a throwing spot throw from there if possible, otherwise drop the zombie. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="1.0", Units="s")) float CarryTimeout = 6.0f;
    /** Walking more than this far off the direction of the target, it faces the way it walks instead. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", ClampMax="180.0", Units="deg")) float CarryAwayDegrees = 110.0f;
    /** This close to its throwing spot it faces the target while it walks (a throw can start before it gets there). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="cm")) float CarryFaceTargetDistance = 500.0f;
    /** A throwing spot this close when the carry starts: it is there already, so it walks in toward the target instead. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="cm")) float CarryAdvanceSpotDistance = 250.0f;
    /** Walking in toward the target only if it covers at least this much before the near standoff ring. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="cm")) float CarryAdvanceMinWalk = 150.0f;
    /** At the end of the carry walk (a high target) it stands holding the zombie this long for a throw, then puts it down. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="s")) float CarryStandSeconds = 1.5f;
    /** In throwing range but the throw is blocked (or too close) this long while carrying: walks to a throwing spot. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="s")) float CarryBlockedRepositionSeconds = 0.5f;
    /** How often it checks whether a throw on the move would get through. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.02", Units="s")) float CarryTossCheckInterval = 0.15f;
    /** Blocked while carrying and no throwing spot found: it searches again only after this long (the search is costly). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="s")) float CarrySpotRetrySeconds = 1.0f;
    /** A throw that found the arc closed at the release keeps the zombie; it tries again after this long... */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="s")) float CarryTossRetrySeconds = 0.5f;
    /** ...and puts it down after this many such throws. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="1")) int32 CarryMaxTossFailures = 3;
    /** Standing throw with nowhere to carry the zombie: holds until facing the target this closely (or this much longer). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", ClampMax="180.0", Units="deg")) float HoldFaceToleranceDegrees = 20.0f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Carry", meta=(ClampMin="0.0", Units="s")) float HoldFaceExtraSeconds = 1.0f;

    // ── Thrown zombie (read by the zombie being carried / thrown) ──
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown") TObjectPtr<UAnimSequence> ThrownFlightAnimation;
    /** Played by the thrown zombie after it lands face down (starts lying prone, head forward, pelvis over the root). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown") TObjectPtr<UAnimSequence> ThrownGetUpAnimation;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="0.1")) float ThrownGetUpPlayRate = 1.2f;
    /** Time the thrown body lies on the ground (limbs settle under physics) before the get-up starts. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="0.0", Units="s")) float ThrownSettleSeconds = 0.55f;
    /** The get-up clip holds its first frame while the lying pose blends into it, then plays. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="0.0", Units="s")) float ThrownGetUpBlendSeconds = 0.6f;
    /** The grabbed zombie moves from where it stood into the hand over this time. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="0.05", Units="s")) float ThrownPullSeconds = 0.5f;
    /** The thrown zombie's AI resumes this long before its get-up clip ends; the clip blends into locomotion meanwhile. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="0.0", Units="s")) float ThrownResumeLeadSeconds = 0.3f;
    /** Waist height while lying after landing. Too low presses the limbs into the floor. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="0.0", Units="cm")) float ThrownLyingWaistHeight = 26.0f;
    /** Damage the thrown zombie itself takes when it lands (normal zombie health 200). 0 turns it off. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="0.0")) float ThrownLandingSelfDamage = 20.0f;
    /** The flight is one forward flip at a steady rate timed to land face down; a short flight spins at most this fast
     *  (the rest is finished on the ground). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="90.0", Units="deg")) float ThrownMaxSpinDegreesPerSecond = 650.0f;
    /** Share of the horizontal flight speed the body keeps sliding on the ground after it lands. 0 stops it dead. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="0.0", ClampMax="1.0")) float ThrownLandingSlideScale = 0.3f;
    /** How fast the landing slide stops (cm/s per second). */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="1.0")) float ThrownLandingSlideDeceleration = 1000.0f;
    /** Hands and feet of a carried zombie kick at about this speed now and then (half in flight). 0 lets them hang. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="0.0", Units="cm/s")) float ThrownStruggleSpeed = 160.0f;
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="0.05", Units="s")) float ThrownStruggleInterval = 0.35f;
    /** The elite confirms on every update (about 30 a second) that the zombie is still in its hand. Without that for this
     *  long (it moved on without releasing it) the zombie lets go by itself; a carry itself has no time limit here. */
    UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Elite|Thrown", meta=(ClampMin="0.1", Units="s")) float HeldHeartbeatTimeoutSeconds = 1.0f;
private:
    void PreserveRagdollJointLengths();
    UPROPERTY(ReplicatedUsing=OnRep_Phase) EPDZombieElitePhase Phase = EPDZombieElitePhase::Idle;
    UPROPERTY(Replicated) TObjectPtr<APDZombie> HeldZombie;
    UPROPERTY(Replicated) float PhaseStartTime = 0.0f;
    UFUNCTION() void OnRep_Phase();
    void SetPhase(EPDZombieElitePhase NewPhase);
    /** Stop only the montages OnRep_Phase played (the StateTree's attack / turn montages are left alone). */
    void StopPhaseMontages(UAnimInstance& Instance, float BlendOutSeconds);
    /** Montages OnRep_Phase played on this machine (pickup, hold, toss). */
    TArray<TWeakObjectPtr<UAnimMontage>> PhaseMontages;
    /** The zombie of this attempt is still reserved / in hand for this elite (Preparing or Held, this carrier). False once
     *  it got away by itself (dropped, freed, taken by another elite). */
    bool IsPayloadHeld() const;
    /** Seconds since the current phase started, on the server clock (same on every machine). */
    float GetPhaseElapsedSeconds() const;
    void UpdateAbility();
    bool ReleaseZombie();
    /** Validate a living target and range. Elevated targets are checked with the full arc. */
    bool CanThrowAt(const AActor* Target, bool bAllowCloseElevated = false) const;
    bool IsElevatedTarget(const AActor& Target) const;
    bool CanPlanThrowFrom(const AActor& Target, const APDZombie& Donor, const FVector& Location) const;
    bool FindClearThrow(const FVector& Start, const AActor& Target, const APDZombie& Donor, FVector& Velocity) const;
    /** Same checks for a body of this capsule's size (Donor, if any, is ignored by the arc sweep). */
    /** bAllowHighArc false: only the low (fast, flat) arc counts. */
    bool CanPlanThrowFrom(const AActor& Target, const UCapsuleComponent& Capsule, const AActor* Donor, const FVector& Location,
        bool bAllowHighArc = true) const;
    bool FindClearThrow(const FVector& Start, const AActor& Target, const UCapsuleComponent& Capsule, const AActor* Donor, FVector& Velocity,
        bool bAllowHighArc = true) const;
    /** The target stands on something (raised above the elite's floor) and its melee cannot reach it even from the
     *  closest place it can walk to (end of a path toward it). Re-checked twice a second. */
    bool IsMeleeBlockedTarget(const AActor& Target);
    /** Fallback for the same: it has stood a while under a target up on something without swinging. The first time it
     *  steps to the closest spot a swing reaches from (MeleeApproach); stuck again, it counts the target as out of reach. */
    bool UpdateMeleeStall(const AActor& Target, float DeltaSeconds);
    void BeginMeleeApproach();
    /** A walkable spot on the standoff ring around Target from which a body of Capsule's size can be thrown up to it,
     *  nearest to the elite first. */
    bool FindThrowSpot(const AActor& Target, const UCapsuleComponent& Capsule, const AActor* Donor, FVector& OutSpot,
        const FVector* Avoid = nullptr) const;
    /** Where the throwing hand will be at the release for a body at Location throwing toward TargetLocation. */
    FVector PlannedReleasePoint(const FVector& Location, const FVector& TargetLocation) const;
    bool IsGoodThrowSpot(const AActor& Target, const UCapsuleComponent& Capsule, const AActor* Donor, const FVector& Spot) const;
    /** Capsule of the zombie kind it throws, for planning before one is in hand. */
    const UCapsuleComponent* GetDonorCapsule() const;
    /** Go to (and wait at) a throwing spot instead of standing under an unreachable target. */
    void UpdateStandoff(AActor& Target);
    /** Walk on with the zombie in hand: toward the target, or for a high target toward a spot it can be thrown from.
     *  False if it cannot move anywhere. */
    bool BeginCarry(AActor& Target);
    /** A walkable point straight in toward the target on the near standoff ring. False if already about that close. */
    bool FindCarryAdvance(const AActor& Target, FVector& OutLocation) const;
    /** Turn toward the target (or the way it walks when heading away) at CarryTurnRateDegrees. */
    void FaceWhileCarrying(const AActor& Target, float DeltaSeconds, bool bForceTarget);
    enum class ECarryToss : uint8 { Ready, NotFacing, OutOfRange, Blocked };
    /** Would a throw started now (released ReleaseSeconds later, a little farther on) get to the target? Blocked also
     *  covers too close / right under a raised target. The steep angle only if bAllowHighArc (standing at a spot). */
    ECarryToss CheckCarryToss(const AActor& Target, bool bAllowHighArc = false) const;
    /** A throw from a carry found the arc closed at the release: retry later / another spot / walk on (CarryMaxTossFailures). */
    void HandleBlockedCarryRelease(float Now);
    /** Target stands on something and Location (a body position) is within RaisedTargetMinThrowDistance of it. */
    bool IsTooCloseToRaisedTarget(const AActor& Target, const FVector& Location) const;
    /** The target this attempt is for still counts (carry mode: alive player; otherwise in normal throw range). */
    bool IsAttemptTargetValid(const AActor* Target) const;
    /** A normal zombie this elite may take (class, alive, on the ground, not taken by someone else). */
    bool IsThrowable(const APDZombie& Other) const;
    UPDZombieThrownComponent* PayloadOf(APDZombie& Other) const;
    /** Go to (fetch) or call over this zombie, then turn to it and pick it up (Seek). */
    bool BeginSeek(AActor* Target, APDZombie& Candidate, double Distance, bool bFetch);
    bool BeginPickup(AActor* Target, APDZombie& Candidate);
    void PauseBrain();
    UFUNCTION() void HandleEliteDeath(APDZombie* Zombie);
    TWeakObjectPtr<AActor> ThrowTarget;
    TWeakObjectPtr<AActor> LastElevatedTarget;
    TWeakObjectPtr<UPDZombieThrownComponent> Payload;
    FPDStartingPartyHealth PartyHealth;
    FTimerHandle AbilityTimer;
    float NextThrowAt = 0.0f;
    float NextSeekAt = 0.0f;
    float LastUpdateTime = 0.0f;
    float RetryPositionAfter = 0.0f;
    float ElevatedTargetMemoryUntil = 0.0f;
    FVector BlockedReleaseLocation = FVector::ZeroVector;
    FVector StandoffGoal = FVector::ZeroVector;
    FVector CarryGoal = FVector::ZeroVector;
    float CarryStartTime = 0.0f;
    /** When the carry walk to a throwing spot ended (0 while still walking); it then stands turning to the target. */
    float CarryStoppedAt = 0.0f;
    /** The walk in toward the target (after reaching the spot, or instead of it) was already tried this carry. */
    bool bCarryAdvanced = false;
    /** This carry goes to a throwing spot (high target, or the throw was blocked / too close) instead of after the target. */
    bool bCarryToSpot = false;
    /** When the throw checks started failing in range (0 = not blocked). */
    float CarryBlockedSince = 0.0f;
    /** Braking to a stop for a standing throw (bThrowOnTheMove off), since CarryStoppingSince. */
    bool bCarryStopping = false;
    float CarryStoppingSince = 0.0f;
    /** The standing toss came from a carry: a release blocked at the last moment walks on with the zombie instead of dropping it. */
    bool bTossFromCarry = false;
    float NextCarryTossCheckAt = 0.0f;
    /** A throwing-spot search while blocked found nothing: the next one waits until then (CarrySpotRetrySeconds). */
    float NextCarrySpotSearchAt = 0.0f;
    int32 CarryTossFailures = 0;
    /** Carrying turns the body toward the target itself: orient-to-movement is off until the attempt ends. */
    bool bCarryRotationSaved = false;
    bool bSavedOrientToMovement = true;
    TWeakObjectPtr<const AActor> MeleeCheckTarget;
    float NextMeleeCheckAt = 0.0f;
    bool bCachedMeleeBlocked = false;
    TWeakObjectPtr<const AActor> StallTarget;
    FVector StallTargetFeet = FVector::ZeroVector;
    /** Closest walkable floor spot to the target found by the last melee reach check. */
    FVector MeleeClosest = FVector::ZeroVector;
    float StallSeconds = 0.0f;
    bool bHasMeleeClosest = false;
    bool bMeleeApproachTried = false;
    bool bStallBlocked = false;
    float NextStandoffPlanAt = 0.0f;
    /** When the current seek (call over or walk to a zombie) gives up. */
    float SeekGiveUpAt = 0.0f;
    bool bHasStandoffGoal = false;
    /** This attempt is for a high target: run to a zombie, grab it anywhere, carry it to a throwing spot, throw. */
    bool bCarryMode = false;
    bool bReleased = false;
    bool bGrabbed = false;
    bool bBrainPaused = false;
    uint8 SavedMovementMode = 0;
};
