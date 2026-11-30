#include "PDRaiderRifleAbility.h"

void UPDRaiderRifleAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	// 약탈자 사격 수치(UPDRaiderRifleStatsData의 Preparation·Burst·WarningShot)는 옛 고정 리듬용이라 새 사격 제어에 쓰지 않는다.
	// 반응·조준·연사 리듬은 GA_PDRaider_Rifle의 기본값(UPDAIRangedAttackAbility)에서 조절한다.
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}
