#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "PDZombieThrownComponent.generated.h"

class APDZombie;
class UAnimMontage;
class UAnimSequence;
class USkeletalMeshComponent;

/** Summoned: called over by an elite, walks to it (AI paused). Preparing: the elite's pickup started, it waits standing. */
UENUM()
enum class EPDZombieThrownPhase : uint8
{
    Free, Summoned, Preparing, Held, Flying, Recovering
};

/** One reservation per living zombie. Owns interruption, flight and return to AI. */
UCLASS()
class PADO_API UPDZombieThrownComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UPDZombieThrownComponent();
    /** Called over by an elite: stop the AI and walk to it. Reserve() by the same elite then starts the pickup.
     *  bComeOver false: only set aside for that elite, which runs over to grab it; the zombie keeps its own AI until then.
     *  InChaseTarget: the player the elite means to throw at; if the pickup is called off, this zombie goes after it. */
    bool Summon(APDZombie& InCarrier, AActor* InChaseTarget = nullptr, bool bComeOver = true);
    bool Reserve(APDZombie& InCarrier, AActor* InChaseTarget = nullptr);
    APDZombie* GetCarrier() const { return Carrier; }
    bool Hold();
    /** ChaseTarget: the player it was thrown at; it goes after that player as soon as it is back on its feet.
     *  LandingDamage: what the thrown zombie itself takes when it lands (the carrier is the instigator: no player kill). */
    bool Launch(const FVector& Velocity, float Damage, float Penetration, AActor* ChaseTarget = nullptr, float LandingDamage = 0.0f);
    /** Server: fall from where it is with no carrier (spawned in the air, e.g. dropped from a ceiling by a boss). The same
     *  flight, landing, slide and get-up as a throw, then back to its AI. An elite carrier normally supplies the clips;
     *  here the caller does: GetUpAnimation at GetUpPlayRate (none: stands straight up after the fallback time),
     *  FlightAnimation optional. No impact or landing damage, and the zombie's own fall damage is off until it is back
     *  to its AI. ChaseTarget: the player it goes after once it is up (as Launch). False if it is dead or already taken. */
    bool StartFall(UAnimSequence* GetUpAnimation, float GetUpPlayRate, UAnimSequence* FlightAnimation = nullptr, AActor* ChaseTarget = nullptr);
    /** Back to its own AI. By: the carrier letting go; nothing happens if it is not this zombie's carrier (another elite
     *  took it meanwhile) or the zombie is already flying / getting up (it finishes on its own). Null: always (its own
     *  timeouts, death, end of play). */
    void Release(const AActor* By = nullptr);
    /** The carrier still has it in hand (sent on every carrier update from the pickup to the release). Without it for
     *  the carrier's HeldHeartbeatTimeoutSeconds the zombie lets go by itself (the carrier moved on without releasing). */
    void KeepHeldBy(const APDZombie& By);
    bool IsReserved() const { return Phase != EPDZombieThrownPhase::Free; }
    EPDZombieThrownPhase GetPhase() const { return Phase; }
    /** Seconds until a body launched upward at VelocityZ from StartZ comes down to LandZ (0 if it never does). */
    static float ComputeFlightSeconds(float StartZ, float VelocityZ, float LandZ, float Gravity);
    /** Forward flip angle (radians, 0..2 pi) after Seconds: one turn at a steady rate timed to finish at FlightSeconds,
     *  never faster than MaxSpinRadiansPerSecond (a short flight then finishes the turn on the ground). */
    static float ComputeFlightSpin(float Seconds, float FlightSeconds, float MaxSpinRadiansPerSecond);
protected:
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
private:
    UPROPERTY(ReplicatedUsing=OnRep_Phase) EPDZombieThrownPhase Phase = EPDZombieThrownPhase::Free;
    UPROPERTY(Replicated) TObjectPtr<APDZombie> Carrier;
    /** Predicted flight time of the current throw (server, from the launch velocity); every machine times the flip to it. */
    UPROPERTY(Replicated) float ExpectedFlightSeconds = 0.0f;
    /** Clips of a carrier-less fall (StartFall); every machine plays them. Unused while an elite carrier supplies its own. */
    UPROPERTY(Replicated) TObjectPtr<UAnimSequence> FallGetUpAnimation;
    UPROPERTY(Replicated) TObjectPtr<UAnimSequence> FallFlightAnimation;
    UPROPERTY(Replicated) float FallGetUpPlayRate = 1.0f;
    /** Get-up / flight clip and rate: the elite carrier's, else the carrier-less fall's. */
    UAnimSequence* GetGetUpAnimation() const;
    float GetGetUpPlayRate() const;
    UAnimSequence* GetFlightAnimation() const;
    /** Landing to back on its own AI (before the resume lead). */
    float GetRecoverySeconds() const;
    /** Server: StartFall turned the zombie's fall damage off; Release() gives back bSavedFallDamage. */
    bool bFallDamageSuppressed = false;
    bool bSavedFallDamage = true;
    UFUNCTION() void OnRep_Phase();
    void SetPhase(EPDZombieThrownPhase NewPhase);
    /** Cosmetic end of a throw on this machine (limb physics off, get-up clip and snapshot cleared, mesh pose back).
     *  Run on Free, and on a client that sees a new pickup start without having seen Free. */
    void ReturnToFree(APDZombie& Zombie);
    /** Put the zombie's skeletal meshes back in their own tick group and drop tick prerequisites on another actor's mesh.
     *  A carrier that dies with the zombie in hand ragdolls with it still attached, and the death ragdoll moves attached
     *  meshes to post physics behind the corpse for good: later throws then drew the limbs a step behind the pelvis. */
    void RestoreMeshTicks(APDZombie& Zombie);
    /** Server: let go of the zombie in hand without a throw (carrier gone or no longer holding it); it falls and gets up. */
    void Drop(APDZombie& Zombie);
    void BeginRecovery();
    void ApplyLandingDamage(APDZombie& Zombie);
    void UpdateVisualPose(APDZombie& Zombie);
    /** Cosmetic, per machine (not on a dedicated server): limbs below the pelvis simulate while the pelvis follows the
     *  tumbling mesh, so the body flails in flight and drapes on the ground. Gameplay still uses the server capsule. */
    void StartBodyPhysics(APDZombie& Zombie);
    void StopBodyPhysics(APDZombie& Zombie);
    void BeginGetUp(APDZombie& Zombie);
    float GetSettleSeconds() const;
    float GetGetUpBlendSeconds() const;
    float GetPullSeconds() const;
    float GetResumeLeadSeconds() const;
    float GetLyingWaistHeight() const;
    /** Server: the landed body keeps sliding on its front with character movement braking, then movement is turned off. */
    void BeginSlide(APDZombie& Zombie);
    void EndSlide(APDZombie& Zombie);
    /** Hands and feet of the carried / flying body kick now and then (cosmetic). */
    void UpdateStruggle(USkeletalMeshComponent& Mesh, float Scale);
    /** Stop the AI (StateTree) and remember the movement settings Release() restores. */
    void PauseAI(APDZombie& Zombie);
    void ApplyImpact(AActor* Other);
    UFUNCTION() void HandleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
        FVector NormalImpulse, const FHitResult& Hit);
    APDZombie* Body() const;
    FVector PreviousLocation = FVector::ZeroVector;
    FVector SavedMeshLocation = FVector::ZeroVector;
    FRotator SavedMeshRotation = FRotator::ZeroRotator;
    FQuat LandingRotation = FQuat::Identity;
    UPROPERTY(Transient) TObjectPtr<UAnimMontage> FlightMontage;
    UPROPERTY(Transient) TObjectPtr<UAnimMontage> GetUpMontage;
    TWeakObjectPtr<AActor> ChaseTarget;
    /** Tick order while reserved: carrier's hand pose -> this component (moves the mesh) -> this zombie's mesh. */
    TWeakObjectPtr<USkeletalMeshComponent> OrderedCarrierMesh;
    bool bTickOrdered = false;
    void OrderTicks(APDZombie& Zombie, bool bEnable);
    /** Each skeletal mesh's own tick group, saved the first time this component sees the zombie taken. */
    TArray<TPair<TWeakObjectPtr<USkeletalMeshComponent>, TEnumAsByte<ETickingGroup>>> SavedMeshTickGroups;
    bool bMeshTickGroupsSaved = false;
    /** Last phase this machine handled in OnRep_Phase (a client can skip phases between updates). */
    EPDZombieThrownPhase LastSeenPhase = EPDZombieThrownPhase::Free;
    /** Server: seconds since the carrier last confirmed the hold (KeepHeldBy); each frame counts at most 0.1 s so a
     *  hitch alone does not drop the zombie. */
    float SecondsSinceHeldHeartbeat = 0.0f;
    FName SavedMeshCollisionProfile;
    /** The zombie mesh profile is "Custom", which can't be re-applied by name; restore these values instead. */
    TEnumAsByte<ECollisionChannel> SavedMeshObjectType = ECC_Pawn;
    TEnumAsByte<ECollisionEnabled::Type> SavedMeshCollisionEnabled = ECollisionEnabled::QueryOnly;
    FCollisionResponseContainer SavedMeshResponses;
    /** Crowd avoidance state of this zombie's path following before it was taken off the crowd while in hand. */
    uint8 SavedCrowdState = 0;
    bool bCrowdStateSaved = false;
    bool bSliding = false;
    bool bSavedSeparateBrakingFriction = false;
    float SavedBrakingDeceleration = 0.0f;
    float SavedBrakingFriction = 0.0f;
    float NextStruggleSeconds = 0.0f;
    /** The limb bodies were given the flight speed (the capsule only gets it on the movement tick after the launch). */
    bool bFlightVelocitySet = false;
    /** Mesh world transform on the last frame before the carrier's hand took the zombie (visual pull-in start). */
    FTransform LastMeshWorld;
    FTransform HeldBlendFrom;
    /** Mesh relative transform that puts the get-up clip's first-frame pelvis where the landed body's pelvis is. */
    FTransform GetUpFromRelative;
    float GetUpStartSeconds = 0.0f;
    bool bHasLastMeshWorld = false;
    bool bHeldBlend = false;
    bool bBodyPhysics = false;
    bool bGettingUp = false;
    bool bGetUpPaused = false;
    /** The lying pose is shown through the anim graph's snapshot blend while the get-up clip holds its first frame. */
    bool bSnapshotBlend = false;
    /** Update rate optimizations are off while reserved; this is the mesh's own setting restored on release. */
    bool bSavedUpdateRateOptimizations = false;
    float StateSeconds = 0.0f;
    float ImpactDamage = 0.0f;
    float ImpactPenetration = 0.0f;
    float LandingSelfDamage = 0.0f;
    bool bHitApplied = false;
    bool bSavedPose = false;
    bool bPausedBrain = false;
    bool bSavedOrientToMovement = true;
    /** PauseAI stored the movement settings below (a zombie only set aside, not paused, keeps its own). */
    bool bMovementSaved = false;
    uint8 SavedMovementMode = 0;
};
