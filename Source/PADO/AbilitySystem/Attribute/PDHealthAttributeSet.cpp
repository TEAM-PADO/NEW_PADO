#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"

#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "GameplayEffectExtension.h"
#include "Net/UnrealNetwork.h"
#include "PADO/AbilitySystem/Rules/PDCampRules.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"

bool FPDDamageEvent::IsExplosion() const
{
	FGameplayTagContainer AssetTags;
	EffectSpec.GetAllAssetTags(AssetTags);
	return AssetTags.HasTagExact(TAG_PD_Damage_Type_Explosion);
}

float FPDDamageEvent::GetHitShakeScale() const
{
	return FMath::Max(0.0f, EffectSpec.GetSetByCallerMagnitude(TAG_PD_Data_Damage_HitShake, false, 0.0f));
}

namespace PDHealthAttributeDefaults
{
	constexpr float MaxHealth = 100.0f;

	/** 최대 체력이 0이 되면 체력이 늘 0이라 살아 있는 상태가 성립하지 않는다. */
	constexpr float MinMaxHealth = 1.0f;
}

UPDHealthAttributeSet::UPDHealthAttributeSet()
	: Health(PDHealthAttributeDefaults::MaxHealth)
	, MaxHealth(PDHealthAttributeDefaults::MaxHealth)
	, Damage(0.0f)
	, ArmorReductionSteps(0.0f)
{
}

void UPDHealthAttributeSet::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 팀원 체력 표시처럼 다른 플레이어도 보므로 모두에게 보낸다.
	DOREPLIFETIME_CONDITION_NOTIFY(UPDHealthAttributeSet, Health, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UPDHealthAttributeSet, MaxHealth, COND_None, REPNOTIFY_Always);
}

bool UPDHealthAttributeSet::PreGameplayEffectExecute(FGameplayEffectModCallbackData& Data)
{
	if (!Super::PreGameplayEffectExecute(Data))
	{
		return false;
	}

	// 죽은 몸은 더 다치지 않는다. 시체를 쏘거나 폭발에 휘말려도 사망 처리가 다시 일어나지 않는다.
	// 방어 횟수도 같이 막아야 다음 피해 알림에 남지 않는다.
	const bool bDamageValue = Data.EvaluatedData.Attribute == GetDamageAttribute() ||
		Data.EvaluatedData.Attribute == GetArmorReductionStepsAttribute();
	return !bDamageValue || !Data.Target.HasMatchingGameplayTag(TAG_PD_State_Dead);
}

void UPDHealthAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	// 방어 횟수는 같은 실행의 Damage보다 먼저 온다. Damage를 처리할 때 함께 읽는다.
	if (Data.EvaluatedData.Attribute != GetDamageAttribute())
	{
		return;
	}

	const float DamageDone = GetDamage();
	const int32 ReductionSteps = FMath::Max(0, FMath::RoundToInt(GetArmorReductionSteps()));
	SetDamage(0.0f);
	SetArmorReductionSteps(0.0f);
	if (DamageDone <= 0.0f)
	{
		return;
	}

	// 하한은 보통 0이다. 캠프처럼 죽지 않는 곳에서는 그 위에서 멈춘다.
	const float OldHealth = GetHealth();
	const float MinHealth = PDCampRules::GetMinimumHealth(GetOwningActor(), OldHealth);
	const float NewHealth = FMath::Clamp(OldHealth - DamageDone, MinHealth, GetMaxHealth());
	SetHealth(NewHealth);

	// Instigator는 논리적 주체(플레이어면 PlayerState), EffectCauser는 아이템·투사체다.
	const FGameplayEffectContextHandle& Context = Data.EffectSpec.GetEffectContext();
	FPDDamageEvent Event(Data.EffectSpec);
	Event.Instigator = Context.GetOriginalInstigator();
	Event.EffectCauser = Context.GetEffectCauser();
	Event.Damage = DamageDone;
	Event.OldHealth = OldHealth;
	Event.NewHealth = NewHealth;
	Event.ArmorReductionSteps = ReductionSteps;
	OnDamaged.Broadcast(Event);
}

void UPDHealthAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);
	ClampAttribute(Attribute, NewValue);
}

void UPDHealthAttributeSet::PreAttributeBaseChange(
	const FGameplayAttribute& Attribute,
	float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);
	ClampAttribute(Attribute, NewValue);
}

void UPDHealthAttributeSet::PostAttributeChange(
	const FGameplayAttribute& Attribute,
	float OldValue,
	float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);

	// 최대 체력이 줄면 넘치는 체력을 깎는다.
	if (Attribute == GetMaxHealthAttribute() && GetHealth() > NewValue)
	{
		if (UAbilitySystemComponent* AbilitySystem = GetOwningAbilitySystemComponent())
		{
			AbilitySystem->ApplyModToAttribute(
				GetHealthAttribute(),
				EGameplayModOp::Override,
				NewValue);
		}
	}
}

void UPDHealthAttributeSet::OnRep_Health(const FGameplayAttributeData& OldHealth)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UPDHealthAttributeSet, Health, OldHealth);
}

void UPDHealthAttributeSet::OnRep_MaxHealth(const FGameplayAttributeData& OldMaxHealth)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UPDHealthAttributeSet, MaxHealth, OldMaxHealth);
}

void UPDHealthAttributeSet::ClampAttribute(const FGameplayAttribute& Attribute, float& NewValue) const
{
	if (Attribute == GetHealthAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxHealth());
	}
	else if (Attribute == GetMaxHealthAttribute())
	{
		NewValue = FMath::Max(NewValue, PDHealthAttributeDefaults::MinMaxHealth);
	}
}
