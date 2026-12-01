#pragma once

#include "Abilities/GameplayAbility.h"
#include "AITypes.h"
#include "Components/ActorComponent.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDRaiderStatsData.h"
#include "TimerManager.h"
#include "PDRaiderFlameAbility.generated.h"

class APDRangedEnemy;
class APDRangedEnemyController;
class UAudioComponent;
class UParticleSystemComponent;
class USoundBase;

/** Situations the boss calls out (§50). */
UENUM(BlueprintType)
enum class EPDRaiderBossBark : uint8
{
	Flank,          // circling around ("going around!")
	TakeCover,      // ducking behind cover under fire
	Opening,        // the target reloads or looks away
	LostTarget,     // the target slipped out of sight
	SwitchTarget,   // turning on the player who hurt it most
	Ambush          // §54: lying in wait at the corner the target keeps peeking from
};

/** Replicates the boss's flame and taunt presentation. */
UCLASS(ClassGroup=(PADO), meta=(BlueprintSpawnableComponent))
class PADO_API UPDRaiderFlameState : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDRaiderFlameState();
	UParticleSystemComponent* GetMuzzle() const;
	void SetFlameActive(bool bActive);
	void SetTauntDuration(float Duration);
	bool IsCommittedAttack() const;
	bool IsClosingRunActive() const { return bClosingRun; }
	void SetClosingRunActive(bool bActive);
	float GetAttackStartRange() const;
	UFUNCTION(BlueprintPure, Category="Raider|Flamethrower")
	static float GetTauntPlaybackPosition(const AActor* Raider);
	/** Server: shouts for backup on every client, at most once per Cooldown. Returns true when the shout played. */
	bool TryCallBackup(float Cooldown);
	/** Server, every 0.25 s: when the boss's controller gets a target after having none (first engagement), shout once.
	 *  After Backup Call Reset Seconds without a target, the next fight shouts again. Called directly by tests. */
	void UpdateEngagement();
	/** The shout rule: a player target after none (a zombie does not count), and the reset time passed since the last fight. */
	static bool ShouldShoutForBackup(bool bPlayerTarget, bool bWasEngaged, double Now, double LastEngagedTime, float ResetSeconds);
	/** Server: calls out a situation on every client unless the same bark played within Cooldown or any bark within Gap.
	 *  Returns true when it was sent (a bark without a sound only logs). */
	bool TryBark(EPDRaiderBossBark Bark, float Cooldown, float Gap);
	/** Server: the tactic the boss is using (for the debug display). */
	void SetDebugText(const FString& Text) { DebugText = Text; }
	const FString& GetDebugText() const { return DebugText; }
	/** Server: the flame ability currently sets the boss's speed. */
	bool IsMoveSpeedOverridden() const { return bMoveSpeedOverridden; }
	void SetMoveSpeedOverridden(bool bOverridden) { bMoveSpeedOverridden = bOverridden; }
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	FTimerHandle EngagementTimer;
	bool bEngaged = false;
	/** Last world time the controller had a target. Negative = never engaged yet. */
	double LastEngagedTime = -1.0;

	UFUNCTION()
	void OnRep_FlameStartTime();
	UFUNCTION()
	void OnRep_Taunt();
	UFUNCTION()
	void OnRep_BackupCall();
	/** On every machine: the boss went down, so its voices stop (the flame stops with the ability). */
	UFUNCTION()
	void HandleLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
	void UpdateAttackLaugh(float Elapsed);
	UAudioComponent* CreateVoiceAudio(FName Name, USoundBase* Sound) const;
	/** Puts the voice on the visible body's head if it was created before the body was ready. */
	void AttachVoiceToHead(UAudioComponent& Audio) const;
	void SetVoiceAttenuation(UAudioComponent& Audio, float FullVolumeRadius, float FalloffDistance) const;

	/** Length of the taunt animation the ABP plays through GetTauntPlaybackPosition (must match the asset). */
	UPROPERTY(EditAnywhere, Category="Flamethrower", meta=(ClampMin="0.1", Units="s"))
	float TauntAnimationLength = 3.0f;

	bool bMoveSpeedOverridden = false;
	UPROPERTY(Replicated)
	bool bClosingRun = false;

	UPROPERTY(EditAnywhere, Category="Flamethrower")
	TObjectPtr<USoundBase> FlameSound;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> FlameAudio;
	UPROPERTY(ReplicatedUsing=OnRep_FlameStartTime)
	double FlameStartTime = -1.0;
	UPROPERTY(EditAnywhere, Category="Flamethrower")
	TObjectPtr<USoundBase> AttackLaughSound;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> AttackLaughAudio;
	bool bAttackLaughFadingOut = false;
	UPROPERTY(EditAnywhere, Category="Flamethrower")
	TObjectPtr<USoundBase> TauntSound;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> TauntAudio;
	UPROPERTY(ReplicatedUsing=OnRep_Taunt)
	FVector2D TauntStartAndDuration = FVector2D::ZeroVector;

	/** Shout when the boss first sees a player (calling for backup). Empty = the taunt voice. */
	UPROPERTY(EditAnywhere, Category="Flamethrower")
	TObjectPtr<USoundBase> BackupCallSound;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> BackupCallAudio;

	/** Server time of the last backup shout, -1 = none yet. */
	UPROPERTY(ReplicatedUsing=OnRep_BackupCall)
	double BackupCallTime = -1.0;

	/** Voice for each call-out. Empty = silent (the bark is still logged and shown by the debug display). */
	UPROPERTY(EditAnywhere, Category="Barks")
	TMap<EPDRaiderBossBark, TObjectPtr<USoundBase>> BarkSounds;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> BarkAudio;

	/** X = bark (EPDRaiderBossBark), Y = server time it started; -1 = none yet. */
	UPROPERTY(ReplicatedUsing=OnRep_Bark)
	FVector2D BarkTypeAndTime = FVector2D(0.0, -1.0);

	UFUNCTION()
	void OnRep_Bark();

	TMap<EPDRaiderBossBark, double> LastBarkTimes;
	double LastAnyBarkTime = -1.0;
	FString DebugText;
};

UCLASS()
class PADO_API UPDRaiderFlameAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UPDRaiderFlameAbility();

protected:
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
	enum class EPhase : uint8 { Waiting, ClosingRun, Windup, Firing, Recovery, Reposition, Pursuit };

	void UpdateAttack();
	void HandleCoverHold(bool bHold);
	void SetPhase(EPhase NextPhase, double Until = 0.0);
	/** Taunt in place for Taunt Duration; the corner chase window starts when it ends. */
	void StartTaunt(double Now);
	/** Run to where the target was last seen (Pursuit phase), then on to its predicted position. */
	void StartRush(double Now);
	void Approach(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const AActor& Target, double Now);
	void Advance(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, double Now);
	void UpdateFlameFocus(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const AActor* Target, const FVector* AimPoint = nullptr);
	/** Target just went out of sight (around a corner): true while the boss keeps chasing its predicted position. */
	bool HasPursuitWindow(double Now) const;
	FVector GetPredictedTargetLocation(double Now) const;
	/** In range but the flame cannot reach the target (too close, low cover): back off, step aside or close in. */
	void SeekFlameLine(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const AActor& Target, double Now);
	bool RequestMove(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, FVector Goal,
		float AcceptanceRadius, bool bAllowPartialPath);
	/** Sets the boss's speed during the attack through the move speed attribute (like the raiders' reaction run), so
	 *  StateTree tasks that save and restore the walking speed in between keep their own values. Speed 0 = stand still. */
	void SetAttackMoveSpeed(float Speed);
	void RestoreMoveSpeed();
	void StopApproach();
	bool CanReach(const APDRangedEnemy& Enemy, const AActor& Target, const UParticleSystemComponent& Muzzle) const;
	/** Clear view from the boss's eyes to the target (for keeping the current target; the sight cone is the controller's job). */
	bool CanSee(const APDRangedEnemy& Enemy, const AActor& Target) const;
	void ApplyPulse(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const UParticleSystemComponent& Muzzle) const;

	/** §50: while out of range, picks and runs a tactic. True = it moved the boss this update (the caller returns);
	 *  false = walk in as before (Direct), or the opening run was just started. */
	bool UpdateTactic(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const AActor& Target, double Now, float Distance);
	bool FindFlankSpot(const APDRangedEnemy& Enemy, const AActor& Target, FVector& OutSpot) const;
	/** bOutCrouch: the spot hides the boss only when crouched (§51). */
	bool FindCoverSpot(const APDRangedEnemy& Enemy, const AActor& Target, FVector& OutSpot, bool& bOutCrouch) const;
	/** §51: ends the cover wait: releases the cover hold and stands the boss up if the tactic cover crouched it. */
	void StandFromTacticCover();
	/** Damage the boss took in the last Window seconds (from Source only when given). */
	float GetRecentDamage(double Now, float Window, const AActor* Source = nullptr) const;
	/** §50: the player who hurt the boss clearly more than the current target, if seen. */
	AActor* PickThreatTarget(APDRangedEnemy& Enemy, const AActor* Current, double Now) const;
	void ShowDebug(const APDRangedEnemy& Enemy, const FString& Text) const;
	/** §54: notes target sightings; a short sighting that hurt the boss and ended in hiding is a peek. */
	void TrackPeeks(bool bHasTarget, double Now);
	/** §54: runs the ambush-then-flank counter while the peeking target is out of sight. False = hand back to the usual chase. */
	bool UpdatePeekCounter(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const AActor& Hidden, double Now);
	/** §54: a spot near the last-seen spot, within flame reach of it, hidden from the target and reachable. */
	bool FindAmbushSpot(const APDRangedEnemy& Enemy, const AActor& Target, FVector& OutSpot) const;
	void EndPeekCounter(bool bClearHistory);
	/** §55: runs the cutoff-then-corner-hold counter while a circling target is out of sight. False = hand back. */
	bool UpdateCircleCounter(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, double Now);
	/** §55: a reachable point round the building ahead of the target, on a path that does not follow the target's trail. */
	bool FindCutoffSpot(const APDRangedEnemy& Enemy, FVector& OutSpot) const;
	/** §55: the reachable spot round the building that sees the most of the way round. */
	bool FindCornerHoldSpot(const APDRangedEnemy& Enemy, FVector& OutSpot) const;
	void EndCircleCounter(bool bClearHistory);

public:
	/** §55: places (oldest first) and velocities where the target slipped out of sight. Its heading turning the same way by at least MinSweep
	 *  degrees = circling. OutCenter / OutRadius / OutDirection (+1 = the yaw round the middle grows, -1 = it shrinks). */
	static bool DetectCircling(const TArray<FVector>& Points, const TArray<FVector>& Velocities, int32 MinCount, float MinSweepDegrees, FVector& OutCenter,
		float& OutRadius, int32& OutDirection);

	/** §54: removes peeks older than Window (from Now) and says whether at least Count remain. */
	static bool HasPeekPattern(TArray<double>& PeekTimes, double Now, float Window, int32 Count);

	/** Server time of the next damage pulse after one at PulseTime: kept on the pulse schedule (no drift from the update
	 *  timer's lateness), and resynced instead of catching up after a long hitch. */
	static double GetNextPulseTime(double Scheduled, double Now, float Interval, float UpdateStep);

	/** §50 scoring: the highest score wins; Current gets Keep Current Bonus. OutScores lists every score (debug). */
	static EPDRaiderBossTactic ChooseTactic(const FPDRaiderBossTacticInput& In, const FPDRaiderBossTactics& Tactics,
		EPDRaiderBossTactic Current, FString* OutScores = nullptr);

	/** True when Viewer's aim points within HalfAngle degrees of Point (players: control rotation). */
	static bool IsAimingAt(const AActor& Viewer, const FVector& Point, float HalfAngle);

private:
	TWeakObjectPtr<APDRangedEnemy> OwnerEnemy;
	TWeakObjectPtr<UPDRaiderFlameState> FlameState;
	TWeakObjectPtr<APDRangedEnemyController> MovingController;
	FAIRequestID ApproachRequest;
	FDelegateHandle CoverHoldHandle;
	FTimerHandle UpdateTimer;
	FPDRaiderFlameStats Tuning;
	EPhase Phase = EPhase::Waiting;
	double PhaseEnd = 0.0;
	double NextPulse = 0.0;
	double NextApproach = 0.0;
	double NextClosingRun = 0.0;
	float SweepYaw = 0.0f;
	TWeakObjectPtr<APDRangedEnemyController> FlameFocusController;
	/** Move speed attribute base and walking speed before the attack changed the speed. */
	TOptional<float> SavedMoveSpeedBase;
	float SavedWalkSpeed = 0.0f;
	float SavedSpeedScale = 1.0f;
	FVector LastAimLocation = FVector::ZeroVector;
	/** Last time the target was seen, with its position and ground velocity then (for the corner chase). */
	/** The player being attacked, kept over a nearly as close one the controller switches to (Target Switch Margin). */
	TWeakObjectPtr<AActor> CommittedTarget;
	bool bHoldingTargetFocus = false;
	TWeakObjectPtr<AActor> PursuitTarget;
	FVector LastSeenLocation = FVector::ZeroVector;
	FVector LastSeenVelocity = FVector::ZeroVector;
	double LastSeenTime = -1.0;
	/** §56: where the chase heads: the last-seen position, kept on the target's real position for Pursuit True Track
	 *  Seconds after losing sight (ChaseTime = when it was last updated, for the prediction). */
	FVector ChaseLocation = FVector::ZeroVector;
	FVector ChaseVelocity = FVector::ZeroVector;
	double ChaseTime = -1.0;
	/** The corner chase window counts from here when later than LastSeenTime (the end of a taunt). Negative = none. */
	double PursuitFrom = -1.0;
	/** Running to the last-seen spot after a burst that lost the target (keeps the chase window open until there). */
	bool bRushToLastSeen = false;
	double RushStartTime = -1.0;
	float StrafeSide = 1.0f;

	/** §50 tactic state. */
	EPDRaiderBossTactic Tactic = EPDRaiderBossTactic::Direct;
	double NextDecision = 0.0;
	/** Flank/cover leg: where to, when it gives up (flank) or when the wait behind cover ends (set on arrival). */
	FVector TacticGoal = FVector::ZeroVector;
	double TacticDeadline = 0.0;
	double CoverWaitUntil = -1.0;
	int32 CoverStreak = 0;
	/** §51: the current cover leg hides by crouching; the boss crouched for it. */
	bool bCoverCrouch = false;
	bool bCrouchedForCover = false;
	/** §51: the boss holds cover (the controller keeps a hidden target instead of stopping the attack and standing it up). */
	bool bTacticCoverHold = false;

	/** §54 peek counter: sighting history and the ambush / flank stage. */
	enum class EPeekStage : uint8 { None, ToAmbush, Ambush, Flank };
	EPeekStage PeekStage = EPeekStage::None;
	double PeekStageEnd = 0.0;
	bool bPrevHadTarget = false;
	double VisibleSince = -1.0;
	TArray<double> PeekTimes;
	TWeakObjectPtr<AActor> PeekTarget;

	/** §55 circle counter: where the target slipped out of sight (time, place) and the cutoff / corner-hold stage. */
	enum class ECircleStage : uint8 { None, Cutoff, ToHold, Hold };
	ECircleStage CircleStage = ECircleStage::None;
	double CircleStageEnd = 0.0;
	struct FLostSighting { double Time = 0.0; FVector Location = FVector::ZeroVector; FVector Velocity = FVector::ZeroVector; };
	TArray<FLostSighting> LostSightings;
	FVector CircleCenter = FVector::ZeroVector;
	float CircleRadius = 0.0f;
	int32 CircleDirection = 1;
	FVector CircleWatchPoint = FVector::ZeroVector;
	double TauntStartedAt = -1.0;
	FString LastScores;
};
