#include "PDRaiderAwarenessSubsystem.h"

#include "PDRaiderStatsComponent.h"
#include "PDRaiderStatsData.h"
#include "PADO/AI/Noise/PDAIShotReconstruction.h"
#include "PADO/AI/Noise/PDNoiseMessage.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "EngineUtils.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDRaiderAwareness, Log, All);

void UPDRaiderAwarenessSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_Client || !UGameplayMessageSubsystem::HasInstance(&InWorld)) return;
	NoiseListener = UGameplayMessageSubsystem::Get(&InWorld).RegisterListener(
		TAG_PD_Message_AI_Noise, this, &ThisClass::HandleNoiseMessage);
}

void UPDRaiderAwarenessSubsystem::Deinitialize()
{
	if (NoiseListener.IsValid()) NoiseListener.Unregister();
	Super::Deinitialize();
}

int32 UPDRaiderAwarenessSubsystem::ReceiveShot(APawn& Shooter, const FVector& ShotStart, const FVector& Impact, const float SpreadTan)
{
	int32 Alerted = 0;
	for (TActorIterator<APDRangedEnemy> It(GetWorld()); It; ++It)
	{
		APDRangedEnemy* Raider = *It;
		UPDRaiderStatsComponent* Stats = Raider->FindComponentByClass<UPDRaiderStatsComponent>();
		const UPDRaiderStatsData* Data = UPDRaiderStatsComponent::FindStats(Raider);
		if (!Stats || !Data || !Raider->IsAlive() || Data->ShotAwarenessRadius <= 0.0f ||
			!UPDRaiderStatsComponent::IsNearShot(Raider->GetActorLocation(), ShotStart, Impact, Data->ShotAwarenessRadius, SpreadTan)) continue;
		UE_LOG(LogPDRaiderAwareness, Verbose, TEXT("%s noticed a shot by %s"), *GetNameSafe(Raider), *GetNameSafe(&Shooter));
		Stats->NotifyShooter(&Shooter);
		++Alerted;
	}
	UE_LOG(LogPDRaiderAwareness, Verbose, TEXT("Shot by %s from %s to %s alerted %d raiders"), *GetNameSafe(&Shooter), *ShotStart.ToCompactString(), *Impact.ToCompactString(), Alerted);
	return Alerted;
}

void UPDRaiderAwarenessSubsystem::HandleNoiseMessage(FGameplayTag Channel, const FPDNoiseMessage& Message)
{
	static const FName GunshotTag(TEXT("Gunshot"));
	APawn* Shooter = Cast<APawn>(Message.Instigator);
	if (Message.NoiseTag != GunshotTag || !Shooter || !Shooter->IsPlayerControlled()) return;

	// Rebuild the shot from the shooter's view following the gun rules (shared with the ranged enemy's threat memory).
	FVector ShotStart;
	FVector Impact;
	float SpreadTan = 0.0f;
	PDAIShotReconstruction::RebuildShot(*Shooter, ShotStart, Impact, SpreadTan);
	ReceiveShot(*Shooter, ShotStart, Impact, SpreadTan);
}
