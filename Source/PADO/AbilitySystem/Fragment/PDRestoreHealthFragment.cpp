#include "PADO/AbilitySystem/Fragment/PDRestoreHealthFragment.h"

#include "AbilitySystemComponent.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Rules/PDUserValueRules.h"
#include "PADO/AbilitySystem/Effect/PDGE_Heal.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"

bool UPDRestoreHealthFragment::Validate(FString& OutError) const
{
	if (!Super::Validate(OutError))
	{
		return false;
	}

	if (Amount <= 0.0f)
	{
		OutError = TEXT("Restore Health의 Amount는 0보다 커야 합니다.");
		return false;
	}

	return true;
}

bool UPDRestoreHealthFragment::CanExecute(
	const FPDActionExecutionContext& Context,
	FString& OutError) const
{
	OutError.Reset();
	const UAbilitySystemComponent* Target = Context.TargetAbilitySystem;
	const UPDHealthAttributeSet* Health = Target ? Target->GetSet<UPDHealthAttributeSet>() : nullptr;
	if (!Health)
	{
		OutError = TEXT("대상에 체력이 없습니다.");
		return false;
	}

	if (Target->HasMatchingGameplayTag(TAG_PD_State_Downed) ||
		Target->HasMatchingGameplayTag(TAG_PD_State_Dead))
	{
		OutError = TEXT("대상이 빈사 또는 사망 상태입니다.");
		return false;
	}

	if (Health->GetHealth() >= Health->GetMaxHealth())
	{
		OutError = TEXT("대상의 체력이 최대입니다.");
		return false;
	}

	return true;
}

bool UPDRestoreHealthFragment::Execute(const FPDActionExecutionContext& Context) const
{
	FString Error;
	if (!Context.SourceAbilitySystem || !CanExecute(Context, Error))
	{
		return false;
	}

	return UPDGE_Heal::ApplyHeal(
		*Context.SourceAbilitySystem,
		*Context.TargetAbilitySystem,
		// 쓰는 사람의 속성으로 보정한다. 동료에게 써도 쓰는 사람 기준이다.
		UPDUserValueRules::Resolve(TAG_PD_Value_HealAmount, Amount, Context.EffectSourceObject, Context.SourceAbilitySystem),
		Context.SourceActor);
}
