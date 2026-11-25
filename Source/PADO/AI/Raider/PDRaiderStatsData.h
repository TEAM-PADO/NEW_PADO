#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PADO/AI/PDStartingPartyHealth.h"
#include "PDRaiderStatsData.generated.h"

class UMaterialInterface;
class UPDRaiderStatsData;

DECLARE_MULTICAST_DELEGATE_OneParam(FPDRaiderStatsEdited, const UPDRaiderStatsData&);

/** Territory behavior: chasing a shooter, guarding the boundary against outside shooters, returning home. */
USTRUCT(BlueprintType)
struct FPDRaiderTerritoryStats
{
	GENERATED_BODY()

	/** How long a raider chases a shooter inside the zone after a hit or a nearby impact. */
	UPROPERTY(EditAnywhere, Category="Territory|Pursuit", meta=(ClampMin="0.5", Units="s"))
	float PursuitSeconds = 8.0f;

	/** Stops chasing this close to the shooter. */
	UPROPERTY(EditAnywhere, Category="Territory|Pursuit", meta=(ClampMin="10", Units="cm"))
	float PursuitAcceptanceRadius = 180.0f;

	/** A visible shooter this close is handed over to normal combat (shooting and cover). */
	UPROPERTY(EditAnywhere, Category="Territory|Pursuit", meta=(ClampMin="0", Units="cm"))
	float CombatHandoffDistance = 650.0f;

	/** Minimum time between territory move orders. */
	UPROPERTY(EditAnywhere, Category="Territory|Pursuit", meta=(ClampMin="0.05", Units="s"))
	float MoveRetrySeconds = 0.45f;

	/** A chase that makes no progress (less than Approach Progress Distance) for this long counts as blocked. */
	UPROPERTY(EditAnywhere, Category="Territory|Pursuit", meta=(ClampMin="0.2", Units="s"))
	float PursuitStuckSeconds = 1.0f;

	/** After a blocked chase (no path, or stuck), the raider fights that shooter from where it is for this long. */
	UPROPERTY(EditAnywhere, Category="Territory|Pursuit", meta=(ClampMin="0", Units="s"))
	float PursuitBlockedSeconds = 3.0f;

	/** The shooter must be this far inside to turn a boundary guard into a chase, and this far outside to end a chase. */
	UPROPERTY(EditAnywhere, Category="Territory|Pursuit", meta=(ClampMin="0", Units="cm"))
	float ShooterZoneHysteresis = 100.0f;

	/** Return fire at the boundary lasts this long after the last hit, nearby impact, or sighting of the outside shooter. */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="0.5", Units="s"))
	float BoundaryGuardSeconds = 10.0f;

	/** Moving at least this far extends the time allowed to reach the boundary or home. */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="1", Units="cm"))
	float ApproachProgressDistance = 75.0f;

	/** Arrival radius at the rifle boundary spot, also kept between the spot and the boundary. */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="5", Units="cm"))
	float BoundaryArrivalRadius = 55.0f;

	/** Arrival radius at a flamethrower firing spot on the boundary. */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="1", Units="cm"))
	float FlameBoundaryArrivalRadius = 10.0f;

	/** Raiders guarding against the same shooter take boundary spots this far apart. 0 = same spot. */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="0", Units="cm"))
	float BoundarySpacing = 150.0f;

	/** A raider pushed this far past the boundary still counts as inside: it keeps its targets and keeps shooting. */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="0", Units="cm"))
	float EdgeTolerance = 60.0f;

	/** Beyond the tolerance by more than this, the raider stops guarding and walks home. */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="0", Units="cm"))
	float EdgeGiveUpDistance = 100.0f;

	/** Time allowed to step back inside after being pushed past the tolerance. */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="0.1", Units="s"))
	float EdgeCorrectionSeconds = 3.0f;

	/** The flamethrower tries spots along the boundary this many degrees to each side of the shooter's direction... */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="1", ClampMax="90", Units="deg"))
	float FlankAngleStep = 15.0f;

	/** ...this many steps per side. */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="0", ClampMax="6"))
	int32 FlankSteps = 2;

	/** A new flamethrower spot closer than this to the current one keeps the current move (no re-path while the shooter moves). */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="1", Units="cm"))
	float FlameGoalRepathDistance = 60.0f;

	/** Height above the boss's center checked for a clear flame line from the body (besides the muzzle). */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="0", Units="cm"))
	float FlameBodyProbeHeight = 45.0f;

	/** While guarding against one shooter, another shooter takes over only if the first has not attacked for this long. */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="0", Units="s"))
	float AttackerSwitchSeconds = 4.0f;

	/** While guarding the boundary the raider's sight reaches this far (the shooter's position is known), so it can return fire
	 *  at a shooter beyond its normal sight range. Back to normal when the guard ends. 0 = keep the normal sight. */
	UPROPERTY(EditAnywhere, Category="Territory|Boundary", meta=(ClampMin="0", Units="cm"))
	float GuardSightRadius = 6000.0f;

	/** Time allowed to walk home after guarding, extended while making progress. */
	UPROPERTY(EditAnywhere, Category="Territory|Return", meta=(ClampMin="0.5", Units="s"))
	float ReturnHomeSeconds = 8.0f;

	/** When the flamethrower cannot reach an outside shooter, the boss hides behind obstacles within this radius
	 *  (spots on the far side of each obstacle from the shooter, nearest first). */
	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="100", Units="cm"))
	float CoverSearchRadius = 2500.0f;

	/** Gap kept between the body and the obstacle at a cover spot. */
	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="0", Units="cm"))
	float CoverEdgeMargin = 30.0f;

	/** Behind low obstacles (hiding only while crouched), crouch after arriving. Off = only obstacles tall enough to stand behind. */
	UPROPERTY(EditAnywhere, Category="Territory|Cover")
	bool bAllowCrouchCover = true;

	/** Time allowed to reach the cover spot. */
	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="1", Units="s"))
	float CoverRetreatSeconds = 12.0f;

	/** If no obstacle works, also try open spots at these distances away from the shooter. */
	UPROPERTY(EditAnywhere, Category="Territory|Cover")
	TArray<float> CoverSearchDistances = {250.0f, 450.0f, 700.0f, 1000.0f};

	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="0.1", Units="s"))
	float CoverCheckInterval = 0.5f;

	/** Retry interval while no cover is found. */
	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="0.1", Units="s"))
	float UncoveredRetryInterval = 1.5f;

	/** Search for new cover once the shooter moves this far. */
	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="10", Units="cm"))
	float CoverRecheckDistance = 250.0f;

	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="5", Units="cm"))
	float RetreatArrivalRadius = 25.0f;

	/** Once the move has stopped, being within the arrival radius plus this much also counts as arrived. */
	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="0", Units="cm"))
	float RetreatStopSlack = 60.0f;

	/** Head height for the hidden check, as a multiple of the capsule half height (also the lowest useful obstacle top). */
	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="1", ClampMax="2.5"))
	float HeadHeightRatio = 1.8f;

	/** Obstacles wider or deeper than this (floors, whole buildings) are not used as cover. */
	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="100", Units="cm"))
	float MaxObstacleExtent = 1500.0f;

	/** Obstacles whose bottom is higher than this above the feet (overhead pieces) are not used as cover. */
	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="0", Units="cm"))
	float MaxObstacleBottomHeight = 100.0f;

	/** Most obstacle spots path-checked per search (nearest first). */
	UPROPERTY(EditAnywhere, Category="Territory|Cover", meta=(ClampMin="1", ClampMax="64"))
	int32 MaxCoverCandidates = 24;

	/** Search box for snapping a cover or flamethrower spot onto the navmesh. */
	UPROPERTY(EditAnywhere, Category="Territory|Cover")
	FVector NavProjectionExtent = FVector(65.0f, 65.0f, 150.0f);
};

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

	/** Running speed while reacting: chasing a shooter, heading to the boundary against an outside shooter,
	 *  or checking a gunshot heard inside the zone. Never slows a raider that is already faster. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="10", Units="cm/s"))
	float ReactionMoveSpeed = 450.0f;

	UPROPERTY(EditAnywhere, Category="Territory", meta=(ShowOnlyInnerProperties))
	FPDRaiderTerritoryStats Territory;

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
	float AttackStartRangeRatio = 0.92f;

	float GetAttackStartRange() const { return Range * AttackStartRangeRatio; }

	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="1", ClampMax="75", Units="deg"))
	float ConeHalfAngle = 28.0f;

	/** Within this distance of the boss's body the flame reaches a target in front even outside the muzzle cone. */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="0", Units="cm"))
	float CloseRangeReach = 180.0f;

	/** "In front" for the close range: within this angle of the boss's facing. */
	UPROPERTY(EditAnywhere, Category="Damage", meta=(ClampMin="10", ClampMax="90", Units="deg"))
	float CloseRangeHalfAngle = 70.0f;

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

	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="10", Units="cm/s"))
	float FireMoveSpeed = 100.0f;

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

	/** Steps stay this far inside the zone boundary... */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0", Units="cm"))
	float ZoneEdgeInset = 100.0f;

	/** ...with this arrival radius when a step was pulled back to that line. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="5", Units="cm"))
	float ZoneEdgeAcceptance = 75.0f;

	/** Taunt and attack laugh voices play at full volume within this distance... */
	UPROPERTY(EditAnywhere, Category="Sound", meta=(ClampMin="0", Units="cm"))
	float VoiceFullVolumeRadius = 400.0f;

	/** ...and fade out over this distance beyond it. */
	UPROPERTY(EditAnywhere, Category="Sound", meta=(ClampMin="0", Units="cm"))
	float VoiceFalloffDistance = 1600.0f;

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

	/** Shot from outside the zone (where the flamethrower cannot reach), the boss shouts and every raider in the zone
	 *  comes to the boundary to return fire. Off = only raiders near the boss respond, as for the others. */
	UPROPERTY(EditAnywhere, Category="Backup")
	bool bCallBackupWhenShotFromOutside = true;

	/** Minimum time between two shouts for backup. The boss shouts once when it starts guarding against a shooter,
	 *  not again while that guard lasts (raiders are still called on every hit). */
	UPROPERTY(EditAnywhere, Category="Backup", meta=(ClampMin="0", Units="s"))
	float BackupCallCooldown = 8.0f;

	/** The shout plays at full volume within this distance of the boss (a shout carries much farther than the taunt). */
	UPROPERTY(EditAnywhere, Category="Backup", meta=(ClampMin="0", Units="cm"))
	float BackupCallFullVolumeRadius = 250.0f;

	/** Beyond the full-volume radius the shout fades out over this distance. */
	UPROPERTY(EditAnywhere, Category="Backup", meta=(ClampMin="0", Units="cm"))
	float BackupCallFalloffDistance = 4000.0f;

	UPROPERTY(EditAnywhere, Category="Backup", meta=(ClampMin="0"))
	float BackupCallVolume = 1.0f;
};
