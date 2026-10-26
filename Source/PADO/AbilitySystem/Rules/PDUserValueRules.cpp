#include "PADO/AbilitySystem/Rules/PDUserValueRules.h"

#include "AbilitySystemComponent.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "PADO/Settings/PDGameplayRulesSettings.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDUserValueRules, Log, All);

float UPDUserValueRules::Apply(
	FGameplayTag Value, float BaseValue, const FGameplayTagContainer& ItemTags, const UAbilitySystemComponent* User) const
{
	float Result = BaseValue;
	for (const FPDUserValueRule& Rule : Rules)
	{
		if (Rule.Value != Value || !Rule.ItemRequirements.RequirementsMet(ItemTags) ||
			!User || !Rule.Attribute.IsValid() || !User->HasAttributeSetForAttribute(Rule.Attribute))
		{
			continue;
		}
		const float UserValue = static_cast<float>(User->GetNumericAttribute(Rule.Attribute));
		Result += Rule.Operation == EPDUserValueOp::Add ? UserValue : -UserValue;
	}
	const float* Minimum = Minimums.Find(Value);
	return Minimum ? FMath::Max(*Minimum, Result) : Result;
}

const UPDUserValueRules* UPDUserValueRules::Get()
{
	const UPDGameplayRulesSettings* Settings = GetDefault<UPDGameplayRulesSettings>();
	const UPDUserValueRules* Rules = Settings ? Settings->UserValueRules.LoadSynchronous() : nullptr;
	if (!Rules)
	{
		static bool bWarned = false;
		if (!bWarned)
		{
			bWarned = true;
			UE_LOG(LogPDUserValueRules, Error, TEXT("사용자 값 규칙 에셋을 찾지 못했습니다: %s"),
				Settings ? *Settings->UserValueRules.ToString() : TEXT("(설정 없음)"));
		}
	}
	return Rules;
}

float UPDUserValueRules::Resolve(
	FGameplayTag Value, float BaseValue, const FGameplayTagContainer& ItemTags, const UAbilitySystemComponent* User)
{
	const UPDUserValueRules* Rules = Get();
	return Rules ? Rules->Apply(Value, BaseValue, ItemTags, User) : BaseValue;
}

float UPDUserValueRules::Resolve(
	FGameplayTag Value, float BaseValue, const UObject* Source, const UAbilitySystemComponent* User)
{
	return Resolve(Value, BaseValue, GetSourceTags(Source), User);
}

FGameplayTagContainer UPDUserValueRules::GetSourceTags(const UObject* Source)
{
	if (const UActorComponent* Component = Cast<UActorComponent>(Source))
	{
		Source = Component->GetOwner();
	}
	FGameplayTagContainer Tags;
	if (const IGameplayTagAssetInterface* TagSource = Cast<IGameplayTagAssetInterface>(Source))
	{
		TagSource->GetOwnedGameplayTags(Tags);
	}
	return Tags;
}
