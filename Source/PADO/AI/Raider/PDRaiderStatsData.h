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

USTRUCT()
struct FPDRaiderFlameStats
{
	GENERATED_BODY()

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

	/** Within this distance of the boss's body the flame reaches a target in front even outside the muzzle cone. */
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
