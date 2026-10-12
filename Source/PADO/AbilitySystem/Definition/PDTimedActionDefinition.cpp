#include "PADO/AbilitySystem/Definition/PDTimedActionDefinition.h"

#include "PADO/AbilitySystem/Ability/PDGA_TimedAction.h"
#include "PADO/AbilitySystem/Targeting/PDActionTargeting.h"

TSubclassOf<UPDGA_Base> UPDTimedActionDefinition::GetAbilityClass() const
{
	return UPDGA_TimedAction::StaticClass();
}

bool UPDTimedActionDefinition::ValidateLifecycle(FString& OutError) const
{
	// 몽타주 경로는 아직 없다. 넣어 두면 조용히 무시되므로 막는다.
	if (IsValid(ActionMontage.Montage))
	{
		OutError = TEXT("Timed Action은 아직 몽타주를 받지 않습니다. 시간은 Duration으로 정합니다.");
		return false;
	}

	if (!ActionTargeting || !ActionTargeting->IsA<UPDInstantActionTargeting>())
	{
		OutError = TEXT("Timed Action은 완료 순간에 대상을 정하는 Instant Targeting이 필요합니다.");
		return false;
	}

	if (Duration <= 0.0f || CheckInterval <= 0.0f)
	{
		OutError = TEXT("Timed Action의 Duration과 CheckInterval은 0보다 커야 합니다.");
		return false;
	}

	return true;
}
