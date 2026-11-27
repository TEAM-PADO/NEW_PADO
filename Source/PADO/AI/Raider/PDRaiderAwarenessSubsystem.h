#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "PDRaiderAwarenessSubsystem.generated.h"

class APawn;
struct FPDNoiseMessage;

/**
 * Server: a player's gunshot that lands or flies within a raider's Shot Awareness Radius makes that raider aware of
 * the shooter (UPDRaiderStatsComponent::NotifyShooter), even from beyond its normal sight.
 * The shot is rebuilt from the shooter's view and gun rules, like the zombies' near-miss check.
 */
UCLASS()
class PADO_API UPDRaiderAwarenessSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** One shot from ShotStart to Impact. Returns the number of raiders it alerted. Called directly by tests. */
	int32 ReceiveShot(APawn& Shooter, const FVector& ShotStart, const FVector& Impact, float SpreadTan);

protected:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	void HandleNoiseMessage(FGameplayTag Channel, const FPDNoiseMessage& Message);
	FGameplayMessageListenerHandle NoiseListener;
};
