#pragma once

#include "Components/ActorComponent.h"
#include "PADO/AI/PDStartingPartyHealth.h"
#include "PDRaiderStatsComponent.generated.h"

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

	/** True for a damage effect (Damage attribute modifier or the shared damage calculation) whose instigator is a raider. */
	static bool IsDamageFromRaider(const struct FGameplayEffectSpec& Spec);

	int32 GetFaceTattoo() const { return FaceTattoo; }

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

	/** Chosen by the server at BeginPlay. INDEX_NONE = no tattoo. */
	UPROPERTY(ReplicatedUsing=OnRep_FaceTattoo)
	int32 FaceTattoo = INDEX_NONE;

	FPDStartingPartyHealth PartyHealth;
	FDelegateHandle AllyDamageQueryHandle;
};
