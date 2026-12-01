#pragma once

#include "Components/ActorComponent.h"
#include "PADO/AI/PDStartingPartyHealth.h"
#include "PDRaiderStatsComponent.generated.h"

class APDRangedEnemyController;
class UPDRaiderStatsData;
class USkeletalMeshComponent;
struct FPDRaiderFaceTattoo;
struct FRandomStream;

UCLASS(ClassGroup=(PADO), meta=(BlueprintSpawnableComponent))
class PADO_API UPDRaiderStatsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDRaiderStatsComponent();

	static const UPDRaiderStatsData* FindStats(const AActor* Raider);

	/** Index into FaceTattoos, or INDEX_NONE for no tattoo. */
	static int32 PickFaceTattoo(int32 TattooCount, float NoTattooChance, const FRandomStream& Random);

	/** Puts the tattoo materials on the face slots. Returns the number of slots changed. */
	static int32 ApplyFaceTattoo(USkeletalMeshComponent& Face, const FPDRaiderFaceTattoo& Tattoo);

	/** True for a raider (grunt or boss): anything with this component. Zombies and the boss flame use it to tell raiders apart. */
	static bool IsRaider(const AActor* Actor);

	static bool IsLiveZombie(const AActor* Candidate);

	/** The raider controller BPs (children of BP_PDRangedEnemyController) return this from their IsHostile override:
	 *  the ranged enemy's own rule (C++ base implementation) plus live zombies. */
	UFUNCTION(BlueprintPure, Category="Raider", meta=(DefaultToSelf="Controller", HidePin="Controller"))
	static bool IsHostileForRaider(const APDRangedEnemyController* Controller, AActor* Candidate);

	/** True for a damage effect (Damage attribute modifier or the shared damage calculation) whose instigator is a raider. */
	static bool IsDamageFromRaider(const struct FGameplayEffectSpec& Spec);

	int32 GetFaceTattoo() const { return FaceTattoo; }

	/** Server: a shot landed or flew close to this raider (being hit goes through the damage event). It reacts as if hit
	 *  from the shooter (the ranged enemy hit response: cover, then watching that way), sees farther (Awareness Sight Radius) until it has had no target for Awareness Seconds, and tells raiders nearby. */
	UFUNCTION(BlueprintCallable, Category="Raider|Awareness")
	void NotifyShooter(APawn* Shooter, bool bTellAllies = true);
	bool IsAwarenessSightActive() const { return bAwareSight; }
	bool IsAllAroundSightActive() const { return bAllAround; }
	/** §56: sees all around until at least Until (switched off as usual once a target is in view or the time is up). */
	void KeepAllAroundSight(double Until);
	/** Every 0.25 s (and from tests): restores the sight after Awareness Seconds without a target. */
	void UpdateAwareness(double Now);

	/** Near-miss rule: within Range (+ spread growth) of the impact point or of the path the shot flew. */
	static bool IsNearShot(const FVector& Location, const FVector& ShotStart, const FVector& Impact, float Range, float SpreadTan);

	/** Server: damage taken in the last Window seconds (from Source only, or from anyone when Source is null). */
	float GetRecentDamage(double Now, float Window, const AActor* Source = nullptr) const;
	/** Server: the player pawn that dealt the most damage in the last Window seconds (null = none), and that damage. */
	APawn* GetTopAttacker(double Now, float Window, float& OutDamage) const;
	/** Records a hit (called by the damage event; tests call it directly). */
	void RecordDamage(AActor* Source, float Amount, double Now);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void OnRep_FaceTattoo();

	void ShowFaceTattoo() const;
	/** Move speed, armor, and rifle bonus from the stats (server). */
	void ApplyCombatStats(class UAbilitySystemComponent& ASC) const;
#if WITH_EDITOR
	void HandleStatsEdited(const UPDRaiderStatsData& Edited);
	FDelegateHandle StatsEditedHandle;
#endif

	UPROPERTY(EditAnywhere, Category="Raider")
	TObjectPtr<UPDRaiderStatsData> Stats;

	/** Use the helmet and vest on this placed raider for its entire armor rating. */
	UPROPERTY(EditInstanceOnly, Category="Raider|Armor")
	bool bArmorFromEquipmentOnly = false;

	/** Chosen by the server at BeginPlay. INDEX_NONE = no tattoo. */
	UPROPERTY(ReplicatedUsing=OnRep_FaceTattoo)
	int32 FaceTattoo = INDEX_NONE;

	UFUNCTION()
	void HandleDamaged(AActor* DamageSource, float AppliedDamage);
	void Notice(APawn& Shooter, bool bTellAllies, bool bTreatAsHit);
	void TickAwareness() { UpdateAwareness(GetWorld()->GetTimeSeconds()); }
	void SetAwareSight(bool bOn);
	void SetAllAroundSight(bool bOn);

	FPDStartingPartyHealth PartyHealth;
	FDelegateHandle AllyDamageQueryHandle;
	FTimerHandle AwarenessTimer;
	bool bAwareSight = false;
	float SavedSightRadius = 0.0f;
	float SavedLoseSightRadius = 0.0f;
	double LastAwareTime = -1.0;
	bool bAllAround = false;
	float SavedPeripheralAngle = 0.0f;
	double AllAroundUntil = -1.0;

	/** Recent hits (server), oldest first; entries older than DamageLogSeconds are dropped. */
	struct FDamageRecord { TWeakObjectPtr<AActor> Source; float Amount = 0.0f; double Time = 0.0; };
	TArray<FDamageRecord> DamageLog;
	static constexpr double DamageLogSeconds = 10.0;
};
