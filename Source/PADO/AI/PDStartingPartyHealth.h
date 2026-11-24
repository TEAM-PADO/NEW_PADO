#pragma once

#include "CoreMinimal.h"
#include "PDStartingPartyHealth.generated.h"

class APDCharacterBase;
class APDRaidGameState;

/** Multipliers on the authored solo health, indexed by the confirmed starting party size. */
USTRUCT()
struct PADO_API FPDPartyHealthMultipliers
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Health", meta=(ClampMin="1.0", ClampMax="10.0"))
	float TwoPlayers = 1.7f;

	UPROPERTY(EditAnywhere, Category="Health", meta=(ClampMin="1.0", ClampMax="10.0"))
	float ThreePlayers = 2.4f;

	UPROPERTY(EditAnywhere, Category="Health", meta=(ClampMin="1.0", ClampMax="10.0"))
	float FourPlayers = 3.1f;

	float Get(int32 StartingPlayerCount) const;
};

/** Applies the confirmed raid health once, after the enemy's base stats are initialized. */
struct PADO_API FPDStartingPartyHealth
{
	void Bind(APDCharacterBase& Enemy, const FPDPartyHealthMultipliers& Multipliers);
	void Unbind();
	float GetMultiplier() const { return AppliedMultiplier; }

private:
	void Apply(APDCharacterBase& Enemy, float Multiplier);

	TWeakObjectPtr<APDRaidGameState> BoundRaid;
	FDelegateHandle RaidStartedHandle;
	float AppliedMultiplier = 1.0f;
};
