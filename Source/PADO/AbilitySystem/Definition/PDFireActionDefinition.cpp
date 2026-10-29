#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"

#include "PADO/AbilitySystem/Ability/PDGA_FireAction.h"
#include "Engine/HitResult.h"
#include "PADO/AbilitySystem/Fragment/PDActionFragment.h"
#include "PADO/AbilitySystem/Fragment/PDApplyMontageHitLagFragment.h"
#include "PADO/AbilitySystem/Struct/PDActionHookStruct.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/AbilitySystem/Targeting/PDActionTargeting.h"

TSubclassOf<UPDGA_Base> UPDFireActionDefinition::GetAbilityClass() const
{
	return UPDGA_FireAction::StaticClass();
}

float UPDFireActionDefinition::GetHeadshotDamageMultiplier() const
{
	return FMath::IsFinite(HeadshotDamageMultiplier) && HeadshotDamageMultiplier > 0.0f
		? HeadshotDamageMultiplier : 1.0f;
}

bool UPDFireActionDefinition::ValidateLifecycle(FString& OutError) const
{
	// 발마다 그 자리에서 대상을 모은다. 몽타주 구간이나 활성화 이벤트가 정하는
	// 대상은 Fire Action에 없다.
	if (!ActionTargeting ||
		!ActionTargeting->IsA<UPDInstantActionTargeting>())
	{
		OutError = TEXT("Fire Action에는 Instant Targeting이 필요합니다.");
		return false;
	}

	if (ActionTargeting->RequiresActivationTarget())
	{
		OutError = TEXT("Fire Action은 활성화 대상이 필요한 Targeting을 쓸 수 없습니다.");
		return false;
	}

	if (!FMath::IsFinite(ShotInterval) || ShotInterval < MinimumShotInterval)
	{
		OutError = FString::Printf(
			TEXT("ShotInterval은 %.3f초 이상의 유한한 값이어야 합니다."),
			MinimumShotInterval);
		return false;
	}

	if (!FMath::IsFinite(HeadshotDamageMultiplier) || HeadshotDamageMultiplier <= 0.0f)
	{
		OutError = TEXT("HeadshotDamageMultiplier는 0보다 큰 유한한 값이어야 합니다.");
		return false;
	}

	if (PelletsPerShot < 1)
	{
		OutError = TEXT("PelletsPerShot은 1 이상이어야 합니다.");
		return false;
	}

	// 판정 선이 여럿이면 OnExecuteStart가 받을 이번 발 결과가 하나로 정해지지 않는다.
	// 그 자리의 탄착 연출은 조용히 재생되지 않으므로 OnTrace로 옮기게 한다.
	// 역경직은 실행 중인 Action Montage 태스크를 늦춘다. 사용 몽타주는 발마다 연출로만 재생하므로
	// 늦출 태스크가 없다. 넣으면 검증은 통과해도 동작하지 않으므로 여기서 막는다.
	for (const FPDActionHookStruct& Hook : ActionHooks)
	{
		for (const UPDActionFragment* Fragment : Hook.Fragments)
		{
			if (Fragment && Fragment->IsA<UPDApplyMontageHitLagFragment>())
			{
				OutError = TEXT(
					"Fire Action은 사용 몽타주를 발마다 연출로만 재생하므로 Montage Hit Lag Fragment를 쓸 수 없습니다.");
				return false;
			}
		}
	}

	if (PelletsPerShot > 1)
	{
		if (const FPDActionHookStruct* StartHook = FindActionHook(TAG_PD_ActionHook_OnExecuteStart))
		{
			for (const UPDActionFragment* Fragment : StartHook->Fragments)
			{
				if (Fragment && Fragment->RequiresShotResult())
				{
					OutError = TEXT(
						"산탄 무기(PelletsPerShot 2 이상)에서 이번 발 결과를 쓰는 Fragment는 OnTrace Hook에 두어야 합니다.");
					return false;
				}
			}
		}
	}

	if (FireMode == EPDFireMode::Burst)
	{
		if (BurstCount < 1)
		{
			OutError = TEXT("점사 발 수는 1 이상이어야 합니다.");
			return false;
		}

		if (!FMath::IsFinite(BurstCooldown) || BurstCooldown < 0.0f)
		{
			OutError = TEXT("BurstCooldown은 0 이상의 유한한 값이어야 합니다.");
			return false;
		}
	}

	return true;
}
