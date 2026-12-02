#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PADO/AI/PDStartingPartyHealth.h"
#include "PDRaiderStatsData.generated.h"

class UMaterialInterface;
class UPDRaiderStatsData;

DECLARE_MULTICAST_DELEGATE_OneParam(FPDRaiderStatsEdited, const UPDRaiderStatsData&);

/** One face tattoo: the material to use for each face material slot. Slots that are not listed keep the default face. */
USTRUCT(BlueprintType)
struct FPDRaiderFaceTattoo
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Appearance")
	TMap<FName, TObjectPtr<UMaterialInterface>> SlotMaterials;
};

UCLASS(Abstract, BlueprintType)
class PADO_API UPDRaiderStatsData : public UDataAsset
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	/** Broadcast when the asset is edited, so raiders already in play pick up the new values (like the zombie stats). */
	static FPDRaiderStatsEdited OnEdited;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	UPROPERTY(EditAnywhere, Category="Survival", meta=(ClampMin="1"))
	float MaxHealth = 100.0f;

	UPROPERTY(EditAnywhere, Category="Survival", meta=(ClampMin="0"))
	int32 HeadArmorGrade = 0;

	UPROPERTY(EditAnywhere, Category="Survival", meta=(ClampMin="0"))
	int32 BodyArmorGrade = 0;

	/** Ignore damage whose instigator is another raider (stray rifle rounds hitting the boss or a grunt). Read at BeginPlay. */
	UPROPERTY(EditAnywhere, Category="Survival")
	bool bIgnoreRaiderDamage = true;

	/** Multiplier for normal movement, including patrol, pursuit, and cover. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0.01"))
	float MoveSpeedMultiplier = 1.0f;

	/** Shot by a player, or a player's shot lands or flies this close: the raider turns to the shooter, sees farther for a
	 *  while and tells nearby raiders. The base ranged enemy only engages targets inside its normal sight. */
	UPROPERTY(EditAnywhere, Category="Awareness", meta=(ClampMin="0", Units="cm"))
	float ShotAwarenessRadius = 300.0f;

	/** Sight distance while aware of a shooter (the normal sight is the base ranged enemy's). */
	UPROPERTY(EditAnywhere, Category="Awareness", meta=(ClampMin="100", Units="cm"))
	float AwarenessSightRadius = 6000.0f;

	/** The wider sight returns to normal after this long without a target. */
	UPROPERTY(EditAnywhere, Category="Awareness", meta=(ClampMin="0.5", Units="s"))
	float AwarenessSeconds = 10.0f;

	/** After a hit or near miss the raider sees all around (360 degrees) this long, so a shooter in plain view behind it is
	 *  found at once; a hidden shooter still gets the ranged enemy search. 0 = keep the normal sight angle. */
	UPROPERTY(EditAnywhere, Category="Awareness", meta=(ClampMin="0", Units="s"))
	float AwarenessAllAroundSeconds = 3.0f;

	/** Raiders within this distance are told about the shooter too (they turn, see farther and go to look). */
	UPROPERTY(EditAnywhere, Category="Awareness", meta=(ClampMin="0", Units="cm"))
	float AwarenessAllyRadius = 1000.0f;

	/** The server picks one of these when the raider starts, and every player sees the same tattoo. Empty = no tattoo. */
	UPROPERTY(EditAnywhere, Category="Appearance")
	TArray<FPDRaiderFaceTattoo> FaceTattoos;

	/** Chance that a raider gets no tattoo even when FaceTattoos has entries. */
	UPROPERTY(EditAnywhere, Category="Appearance", meta=(ClampMin="0", ClampMax="1"))
	float NoTattooChance = 0.0f;

	/** Name of the skeletal mesh component that shows the face. */
	UPROPERTY(EditAnywhere, Category="Appearance")
	FName FaceComponentName = TEXT("Face");
};

UCLASS(BlueprintType)
class PADO_API UPDRaiderRifleStatsData : public UPDRaiderStatsData
{
	GENERATED_BODY()

public:
	/** Percentage added to the active gun's damage before armor reduction. */
	UPROPERTY(EditAnywhere, Category="Rifle", meta=(ClampMin="0", DisplayName="Rifle Damage Bonus (%)"))
	float RifleDamageBonusPercent = 0.0f;

	UPROPERTY(EditAnywhere, Category="Rifle", meta=(ClampMin="0.01", Units="s"))
	float Preparation = 0.5f;

	UPROPERTY(EditAnywhere, Category="Rifle", meta=(ClampMin="0.01", Units="s"))
	float VolleyRest = 0.5f;

	UPROPERTY(EditAnywhere, Category="Rifle", meta=(ClampMin="0.01", Units="s"))
	float MinBurstDuration = 1.0f;

	UPROPERTY(EditAnywhere, Category="Rifle", meta=(ClampMin="0.01", Units="s"))
	float MaxBurstDuration = 1.5f;

	UPROPERTY(EditAnywhere, Category="Rifle", meta=(ClampMin="0", ClampMax="45", Units="deg"))
	float BurstSpread = 5.0f;

	UPROPERTY(EditAnywhere, Category="Rifle|Warning Shot", meta=(ClampMin="1"))
	int32 WarningShotCount = 1;

	UPROPERTY(EditAnywhere, Category="Rifle|Warning Shot", meta=(ClampMin="0", Units="s"))
	float WarningShotInterval = 0.3f;
};

/** What the boss does while its target is out of flame range (picked by score, §50). */
UENUM()
enum class EPDRaiderBossTactic : uint8
{
	Direct,     // walk straight at the target (the old behavior)
	Flank,      // circle to a spot outside the target's aim, near cover
	Cover,      // duck behind cover for a moment while under fire
	Opening,    // the target is reloading or looking away: run in at once
	Ambush,     // §54: the target keeps peeking from a corner: wait out of its sight next to the corner (not scored; set by the peek counter)
	Cutoff      // §55: the target keeps circling a building: go the other way round to meet it, or hold a corner (not scored)
};

/** The facts a tactic choice is scored on (built every decision; tests fill it directly). */
struct FPDRaiderBossTacticInput
{
	float Distance = 0.0f;            // boss to target
	float RecentDamage = 0.0f;        // damage taken in the hit-react window
	float HealthRatio = 1.0f;
	bool bTargetAimingAtBoss = false; // the target's aim is within Exposed Angle of the boss
	bool bTargetReloading = false;
	bool bFlankSpot = false;          // a flank spot was found
	bool bCoverSpot = false;          // a cover spot was found
	bool bOpeningReady = false;       // the closing run is off cooldown and the target is within opening distance
	int32 CoverStreak = 0;            // cover waits in a row
};

/** Smart-boss tuning (§50). Every weight is a score added when its condition holds; the highest score wins. */
USTRUCT()
struct FPDRaiderBossTactics
{
	GENERATED_BODY()

	/** Off = the old fixed behavior (walk straight in, always taunt after a burst). */
	UPROPERTY(EditAnywhere, Category="Tactics")
	bool bEnabled = true;

	/** How often the boss picks a new tactic while out of range (a chosen one is kept at least this long). */
	UPROPERTY(EditAnywhere, Category="Tactics", meta=(ClampMin="0.2", Units="s"))
	float DecisionSeconds = 1.0f;

	/** "Under fire" looks at the damage taken over this window. */
	UPROPERTY(EditAnywhere, Category="Tactics|Hit React", meta=(ClampMin="0.1", Units="s"))
	float HitReactWindow = 2.0f;

	/** Damage in the window that counts as under fire: no taunt after a burst, flank or cover instead of walking in. */
	UPROPERTY(EditAnywhere, Category="Tactics|Hit React", meta=(ClampMin="0"))
	float HitReactDamage = 4.0f;   // elite-armored boss: about 6 rifle hits

	/** A taunt is cut short (the boss moves) once this much damage lands during it. */
	UPROPERTY(EditAnywhere, Category="Tactics|Hit React")
	bool bInterruptTauntOnHeavyHit = true;

	UPROPERTY(EditAnywhere, Category="Tactics|Hit React", meta=(ClampMin="0", EditCondition="bInterruptTauntOnHeavyHit"))
	float TauntInterruptDamage = 6.0f;

	/** The target "aims at the boss" when its aim is within this angle of the boss. Outside it (or reloading) = an opening. */
	UPROPERTY(EditAnywhere, Category="Tactics|Opening", meta=(ClampMin="5", ClampMax="90", Units="deg"))
	float ExposedAngle = 35.0f;

	/** An opening is used only within this distance (one closing run reaches it). */
	UPROPERTY(EditAnywhere, Category="Tactics|Opening", meta=(ClampMin="0", Units="cm"))
	float OpeningMaxDistance = 2100.0f;

	/** Flank spots: this far from the target (on the navmesh), turned 40-110 degrees away from the line to the boss. */
	UPROPERTY(EditAnywhere, Category="Tactics|Flank", meta=(ClampMin="100", Units="cm"))
	float FlankRadius = 550.0f;

	/** A flank leg ends after this long (then the boss decides again). */
	UPROPERTY(EditAnywhere, Category="Tactics|Flank", meta=(ClampMin="0.5", Units="s"))
	float FlankMaxSeconds = 2.5f;

	/** Cover spots are searched within this distance of the boss (body blocked from the target's eyes, see below). */
	UPROPERTY(EditAnywhere, Category="Tactics|Cover", meta=(ClampMin="100", Units="cm"))
	float CoverSearchRadius = 1000.0f;

	/** Wait behind cover this long, then decide again. */
	UPROPERTY(EditAnywhere, Category="Tactics|Cover", meta=(ClampMin="0", Units="s"))
	float CoverWaitSeconds = 1.5f;

	/** At most this many cover waits in a row (the boss must come out after). */
	UPROPERTY(EditAnywhere, Category="Tactics|Cover", meta=(ClampMin="0"))
	int32 MaxCoverStreak = 2;

	/** §51: a cover counts only when the body is blocked (bullet channel) at the waist and at this fraction of its height. */
	UPROPERTY(EditAnywhere, Category="Tactics|Cover", meta=(ClampMin="0.4", ClampMax="1"))
	float CoverHideHeightRatio = 0.9f;

	/** §51: low cover that hides the boss only when crouched is used by crouching there. */
	UPROPERTY(EditAnywhere, Category="Tactics|Cover")
	bool bAllowCrouchCover = true;

	/** §51: a cover or flank spot is skipped when its path is partial or longer than the straight distance times this. */
	UPROPERTY(EditAnywhere, Category="Tactics|Cover", meta=(ClampMin="1"))
	float CoverPathMaxRatio = 2.0f;

	/** §51: the boss walks to within this distance of a cover spot (cover can be narrow; a loose stop leaves it outside). */
	UPROPERTY(EditAnywhere, Category="Tactics|Cover", meta=(ClampMin="5", Units="cm"))
	float CoverArriveRadius = 30.0f;

	/** §51: paths checked per decision (nearest candidates first), for cover and flank each. */
	UPROPERTY(EditAnywhere, Category="Tactics|Cover", meta=(ClampMin="1"))
	int32 CoverMaxPathChecks = 4;

	/** Moving speed of flank and cover legs, before the boss's movement scale. */
	UPROPERTY(EditAnywhere, Category="Tactics", meta=(ClampMin="10", Units="cm/s"))
	float TacticMoveSpeed = 520.0f;

	UPROPERTY(EditAnywhere, Category="Tactics|Score")
	float DirectBase = 1.0f;
	/** Subtracted from walking straight in while the target aims at the boss. */
	UPROPERTY(EditAnywhere, Category="Tactics|Score")
	float DirectAimedPenalty = 0.8f;
	UPROPERTY(EditAnywhere, Category="Tactics|Score")
	float DirectUnderFirePenalty = 1.0f;
	UPROPERTY(EditAnywhere, Category="Tactics|Score")
	float FlankBase = 0.6f;
	UPROPERTY(EditAnywhere, Category="Tactics|Score")
	float FlankAimedBonus = 0.7f;
	UPROPERTY(EditAnywhere, Category="Tactics|Score")
	float FlankUnderFireBonus = 0.3f;
	UPROPERTY(EditAnywhere, Category="Tactics|Score")
	float CoverBase = 0.0f;
	UPROPERTY(EditAnywhere, Category="Tactics|Score")
	float CoverUnderFireBonus = 1.7f;
	/** Added for low health (scaled by 1 - health ratio). */
	UPROPERTY(EditAnywhere, Category="Tactics|Score")
	float CoverLowHealthBonus = 0.8f;
	UPROPERTY(EditAnywhere, Category="Tactics|Score")
	float OpeningBonus = 2.5f;
	/** Added to the tactic in use, so a close score does not flip it. */
	UPROPERTY(EditAnywhere, Category="Tactics|Score")
	float KeepCurrentBonus = 0.3f;

	/** Switch to the player who dealt at least this much damage in Threat Window more than the current target. 0 = off. */
	UPROPERTY(EditAnywhere, Category="Tactics|Threat", meta=(ClampMin="0"))
	float ThreatSwitchDamage = 8.0f;

	UPROPERTY(EditAnywhere, Category="Tactics|Threat", meta=(ClampMin="0.5", Units="s"))
	float ThreatWindow = 4.0f;

	/** The same bark is not repeated within this time; any two barks are at least Bark Gap apart. */
	UPROPERTY(EditAnywhere, Category="Tactics|Barks", meta=(ClampMin="0", Units="s"))
	float BarkCooldown = 6.0f;

	UPROPERTY(EditAnywhere, Category="Tactics|Barks", meta=(ClampMin="0", Units="s"))
	float BarkGap = 2.0f;

	/** §54: a target that keeps peeking from a corner (short exposures that hurt the boss) gets an ambush at the corner, then a flank,
	 *  instead of the boss running into the corner each time. */
	UPROPERTY(EditAnywhere, Category="Tactics|Peek")
	bool bPeekCounter = true;

	/** A sighting this short (or shorter) that ends with the target hiding counts as a peek. */
	UPROPERTY(EditAnywhere, Category="Tactics|Peek", meta=(ClampMin="0.1", Units="s", EditCondition="bPeekCounter"))
	float PeekMaxExposure = 2.5f;

	/** Damage the boss must take during that sighting for it to count. */
	UPROPERTY(EditAnywhere, Category="Tactics|Peek", meta=(ClampMin="0", EditCondition="bPeekCounter"))
	float PeekMinDamage = 1.0f;

	/** A target nearer than this when it hides does not count as peeking (the usual close fight handles it). */
	UPROPERTY(EditAnywhere, Category="Tactics|Peek", meta=(ClampMin="0", Units="cm", EditCondition="bPeekCounter"))
	float PeekMinDistance = 450.0f;

	/** Peeks counted within this window. */
	UPROPERTY(EditAnywhere, Category="Tactics|Peek", meta=(ClampMin="1", Units="s", EditCondition="bPeekCounter"))
	float PeekWindow = 15.0f;

	/** This many peeks in the window start the counter. */
	UPROPERTY(EditAnywhere, Category="Tactics|Peek", meta=(ClampMin="1", EditCondition="bPeekCounter"))
	int32 PeekCount = 3;

	/** The ambush spot is at most this fraction of the flame range from where the target was last seen (it re-emerges there). */
	UPROPERTY(EditAnywhere, Category="Tactics|Peek", meta=(ClampMin="0.2", ClampMax="1", EditCondition="bPeekCounter"))
	float AmbushRangeFraction = 0.8f;

	/** Time allowed to reach the ambush spot. */
	UPROPERTY(EditAnywhere, Category="Tactics|Peek", meta=(ClampMin="0.5", Units="s", EditCondition="bPeekCounter"))
	float AmbushMaxTravelSeconds = 4.0f;

	/** Wait at the ambush spot, watching the corner, this long. */
	UPROPERTY(EditAnywhere, Category="Tactics|Peek", meta=(ClampMin="0.5", Units="s", EditCondition="bPeekCounter"))
	float AmbushHoldSeconds = 4.0f;

	/** Then flank around to the target's real position for this long before the usual chase. */
	UPROPERTY(EditAnywhere, Category="Tactics|Peek", meta=(ClampMin="0.5", Units="s", EditCondition="bPeekCounter"))
	float PeekFlankSeconds = 4.0f;

	/** §55: a target that keeps slipping out of sight while circling one building is met from the other side
	 *  (or watched from a corner) instead of being followed round. */
	UPROPERTY(EditAnywhere, Category="Tactics|Circle")
	bool bCircleCounter = true;

	/** Places where the target slipped out of sight are kept this long. */
	UPROPERTY(EditAnywhere, Category="Tactics|Circle", meta=(ClampMin="1", Units="s", EditCondition="bCircleCounter"))
	float CircleWindow = 20.0f;

	/** At least this many such places (each hidden from the one before, so a wall stood between). */
	UPROPERTY(EditAnywhere, Category="Tactics|Circle", meta=(ClampMin="3", EditCondition="bCircleCounter"))
	int32 CircleMinSightings = 3;

	/** ...that together went this far round their middle, all the same way, count as circling. */
	UPROPERTY(EditAnywhere, Category="Tactics|Circle", meta=(ClampMin="60", ClampMax="540", Units="deg", EditCondition="bCircleCounter"))
	float CircleMinSweepDegrees = 150.0f;

	/** The meeting point is this far ahead of the last-seen place, round the building in the target's direction. */
	UPROPERTY(EditAnywhere, Category="Tactics|Circle", meta=(ClampMin="30", ClampMax="270", Units="deg", EditCondition="bCircleCounter"))
	float CutoffLeadDegrees = 110.0f;

	/** Only a meeting point the boss reaches within this long is used. */
	UPROPERTY(EditAnywhere, Category="Tactics|Circle", meta=(ClampMin="1", Units="s", EditCondition="bCircleCounter"))
	float CutoffMaxTravelSeconds = 6.0f;

	/** No meeting point, or nobody came: hold the corner that sees most of the way round for this long. */
	UPROPERTY(EditAnywhere, Category="Tactics|Circle", meta=(ClampMin="0.5", Units="s", EditCondition="bCircleCounter"))
	float CornerHoldSeconds = 4.0f;
};

USTRUCT()
struct FPDRaiderFlameStats
{
	GENERATED_BODY()

	/** Smart-boss choices while out of range, hit reactions, target threat, barks (§50). */
	UPROPERTY(EditAnywhere, Category="Tactics")
	FPDRaiderBossTactics Tactics;

	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="0"))
	float DamagePerPulse = 5.0f;

	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="0.1", Units="s"))
	float PulseInterval = 0.2f;

	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="100", Units="cm"))
	float Range = 650.0f;

	/** The burst starts once the target is within this share of the range. */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="0.3", ClampMax="1"))
	float AttackStartRangeRatio = 0.72f;

	float GetAttackStartRange() const { return Range * AttackStartRangeRatio; }

	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="1", ClampMax="75", Units="deg"))
	float ConeHalfAngle = 28.0f;

	/** Within this distance (3D, height included) of the boss's body the flame reaches a target in front even outside the muzzle cone. */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="0", Units="cm"))
	float CloseRangeReach = 180.0f;

	/** "In front" for the close range: within this angle of the boss's facing. */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="10", ClampMax="90", Units="deg"))
	float CloseRangeHalfAngle = 70.0f;

	/** Height above the boss's center checked for a clear flame line from the body (besides the muzzle). */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="0", Units="cm"))
	float BodyProbeHeight = 45.0f;

	/** Besides the target's center, the flame line is also checked this much higher (over low cover). */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="0", Units="cm"))
	float UpperAimHeight = 50.0f;

	/** Armor penetration of each flame hit (0 = body armor applies fully). */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="0"))
	float ArmorPenetration = 0.0f;

	UPROPERTY(EditAnywhere, Category="Timing", meta=(ClampMin="0.1", Units="s"))
	float Windup = 0.5f;

	/** Playback speed of the five-second burst sound follows this duration. */
	UPROPERTY(EditAnywhere, Category="Timing", meta=(ClampMin="2.5", ClampMax="10", Units="s"))
	float BurstDuration = 5.0f;

	UPROPERTY(EditAnywhere, Category="Timing", meta=(ClampMin="0.1", Units="s"))
	float TauntDuration = 3.0f;

	/** A burst always plays to its end, even when the target is lost. When the target is not seen at its end: on = run to
	 *  where it was last seen right away, off = taunt in place first, then run there. A target still seen gets the taunt. */
	UPROPERTY(EditAnywhere, Category="Timing")
	bool bSkipTauntWhenTargetLost = true;

	/** Walking speed while firing (about 75 % of a running player, 500). */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="10", Units="cm/s"))
	float FireMoveSpeed = 375.0f;

	/** When the target goes out of sight (around a wall) during the attack, keep chasing its predicted position this long. 0 = off. */
	UPROPERTY(EditAnywhere, Category="Pursuit", meta=(ClampMin="0", Units="s"))
	float PursuitSeconds = 2.0f;

	/** The predicted position: last seen position + its velocity then, this much ahead of the time since it was seen. */
	UPROPERTY(EditAnywhere, Category="Pursuit", meta=(ClampMin="0", Units="s"))
	float PursuitLeadSeconds = 0.6f;

	/** Running speed of the corner chase when not firing, before the boss's movement scale. */
	UPROPERTY(EditAnywhere, Category="Pursuit", meta=(ClampMin="10", Units="cm/s"))
	float PursuitSpeed = 500.0f;

	/** §56: while chasing a target it lost, the boss sees all around (a target that slips round a wall and comes out
	 *  beside or behind it is found at once). Off again once a target is in view. */
	UPROPERTY(EditAnywhere, Category="Pursuit")
	bool bAllAroundSightWhilePursuing = true;

	/** §56: for this long after losing sight the chase heads for the target's real position (the boss still knows
	 *  where it went round the corner); after that, for the last known position and its prediction. 0 = off. */
	UPROPERTY(EditAnywhere, Category="Pursuit", meta=(ClampMin="0", Units="s"))
	float PursuitTrueTrackSeconds = 1.25f;

	/** After a burst that lost the target, the boss runs (Pursuit Speed) to where it was last seen; this caps that run. */
	UPROPERTY(EditAnywhere, Category="Pursuit", meta=(ClampMin="0", Units="s"))
	float RushToLastSeenMaxSeconds = 6.0f;

	/** Arrival distance at the last-seen spot; from there the corner chase (Pursuit Seconds) heads for the predicted position. */
	UPROPERTY(EditAnywhere, Category="Pursuit", meta=(ClampMin="10", Units="cm"))
	float RushArrivalRadius = 100.0f;

	/** Brief closing run before the burst, in cm/s before the boss's movement scale. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0", Units="cm/s"))
	float ClosingRunSpeed = 950.0f;

	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0", Units="s"))
	float ClosingRunDuration = 1.8f;

	/** Rest after a missed run before the next attempt. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0.1", Units="s"))
	float ClosingRunCooldown = 1.5f;

	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0", Units="s"))
	float FlameLeadTime = 0.3f;

	/** The boss keeps attacking the player it is on while that player is still in view and at most this much farther than the
	 *  one the shared target choice now prefers (two players at nearly the same distance no longer flip the target). 0 = off. */
	UPROPERTY(EditAnywhere, Category="Targeting", meta=(ClampMin="0", Units="cm"))
	float TargetSwitchMargin = 300.0f;

	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="1", Units="deg/s"))
	float FlameSweepDegreesPerSecond = 140.0f;

	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="100", Units="cm"))
	float FireStandOffDistance = 260.0f;

	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0.1", Units="s"))
	float RepositionTime = 0.65f;

	/** Out of range, the boss walks toward the target until within this share of the range. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0.1", ClampMax="1"))
	float ApproachStopRatio = 0.52f;

	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0.1", Units="s"))
	float ApproachRetrySeconds = 0.75f;

	/** How often the boss picks its next step while firing or repositioning. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0.05", Units="s"))
	float AdvanceRetrySeconds = 0.35f;

	/** Longest single step toward the target while firing. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="10", Units="cm"))
	float MaxAdvanceStep = 220.0f;

	/** Side step when already close enough to the target. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="10", Units="cm"))
	float StrafeDistance = 140.0f;

	/** Steps toward the target shorter than this are skipped (a side step is taken instead). */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0", Units="cm"))
	float MinAdvanceDistance = 45.0f;

	/** Arrival radius of each firing step. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="5", Units="cm"))
	float StepAcceptanceRadius = 20.0f;

	/** Taunt and attack laugh voices play at full volume within this distance... */
	UPROPERTY(EditAnywhere, Category="Sound", meta=(ClampMin="0", Units="cm"))
	float VoiceFullVolumeRadius = 400.0f;

	/** ...and fade out over this distance beyond it. */
	UPROPERTY(EditAnywhere, Category="Sound", meta=(ClampMin="0", Units="cm"))
	float VoiceFalloffDistance = 1600.0f;

	/** When the flame stops early (target lost), the attack laugh fades out over this time. 0 = it plays to its end. */
	UPROPERTY(EditAnywhere, Category="Sound", meta=(ClampMin="0", Units="s"))
	float AttackLaughFadeOutSeconds = 0.0f;

	UPROPERTY(EditAnywhere, Category="Sound", meta=(ClampMin="0", Units="cm"))
	float FlameSoundFullVolumeRadius = 400.0f;

	UPROPERTY(EditAnywhere, Category="Sound", meta=(ClampMin="0", Units="cm"))
	float FlameSoundFalloffDistance = 1600.0f;

	/** The burst start makes a noise that zombies and others can hear within this radius. 0 = silent. */
	UPROPERTY(EditAnywhere, Category="Noise", meta=(ClampMin="0", Units="cm"))
	float NoiseRadius = 1000.0f;
};

UCLASS(BlueprintType)
class PADO_API UPDRaiderBossStatsData : public UPDRaiderStatsData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Survival", meta=(DisplayName="Starting Party Health Multipliers"))
	FPDPartyHealthMultipliers PartyHealthMultipliers;

	UPROPERTY(EditAnywhere, Category="Flamethrower", meta=(ShowOnlyInnerProperties))
	FPDRaiderFlameStats Flame;

	/** The boss shouts once when it first finds a target. After this long without a target, the next fight shouts again. */
	UPROPERTY(EditAnywhere, Category="Backup", meta=(ClampMin="0", Units="s"))
	float BackupCallResetSeconds = 20.0f;

	/** The shout plays at full volume within this distance of the boss (a shout carries much farther than the taunt). */
	UPROPERTY(EditAnywhere, Category="Backup", meta=(ClampMin="0", Units="cm"))
	float BackupCallFullVolumeRadius = 250.0f;

	/** Beyond the full-volume radius the shout fades out over this distance. */
	UPROPERTY(EditAnywhere, Category="Backup", meta=(ClampMin="0", Units="cm"))
	float BackupCallFalloffDistance = 4000.0f;

	UPROPERTY(EditAnywhere, Category="Backup", meta=(ClampMin="0"))
	float BackupCallVolume = 1.0f;
};
