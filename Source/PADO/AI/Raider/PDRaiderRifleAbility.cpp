#include "PDRaiderRifleAbility.h"

#include "PDRaiderStatsComponent.h"
#include "PDRaiderStatsData.h"

void UPDRaiderRifleAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	const AActor* Raider = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	const UPDRaiderRifleStatsData* Stats = Cast<UPDRaiderRifleStatsData>(UPDRaiderStatsComponent::FindStats(Raider));
	if (Stats)
	{
		PreparationSeconds = Stats->Preparation;
		VolleyRestSeconds = Stats->VolleyRest;
		BurstDurationMinSeconds = Stats->MinBurstDuration;
		BurstDurationMaxSeconds = FMath::Max(Stats->MinBurstDuration, Stats->MaxBurstDuration);
		BurstSpreadHalfAngle = Stats->BurstSpread;
		WarningShotCount = Stats->WarningShotCount;
		WarningShotIntervalSeconds = Stats->WarningShotInterval;
	}
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}
