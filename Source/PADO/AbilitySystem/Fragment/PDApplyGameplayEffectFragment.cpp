#include "PADO/AbilitySystem/Fragment/PDApplyGameplayEffectFragment.h"

#include "AbilitySystemComponent.h"
#include "GameFramework/Actor.h"
#include "GameplayEffect.h"
#include "PADO/AbilitySystem/Ability/PDGA_Base.h"
#include "PADO/AbilitySystem/Fragment/PDActionExecutionContext.h"
#include "PADO/AbilitySystem/Struct/PDSetByCallerValueStruct.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"

bool UPDApplyGameplayEffectFragment::Validate(FString& OutError) const
{
	if (!EffectRecipe.Validate(OutError))
	{
		return false;
	}

	if (bTrackUntilAbilityEnds)
	{
		const UGameplayEffect* EffectCDO = EffectRecipe.EffectClass
			? EffectRecipe.EffectClass->GetDefaultObject<UGameplayEffect>()
			: nullptr;
		if (!EffectCDO ||
			EffectCDO->DurationPolicy != EGameplayEffectDurationType::Infinite)
		{
			OutError = FString::Printf(
				TEXT("GA 종료까지 추적할 Effect '%s'는 Infinite Duration이어야 합니다."),
				*GetNameSafe(EffectCDO));
			return false;
		}
	}

	return true;
}

bool UPDApplyGameplayEffectFragment::DeclaresSetByCallerTag(
	FGameplayTag DataTag) const
{
	return EffectRecipe.SetByCallers.ContainsByPredicate(
		[DataTag](const FPDSetByCallerValueStruct& Value)
		{
			return Value.DataTag.MatchesTagExact(DataTag);
		});
}

void UPDApplyGameplayEffectFragment::AppendDeclaredSetByCallerTags(
	FGameplayTagContainer& OutTags) const
{
	for (const FPDSetByCallerValueStruct& Value : EffectRecipe.SetByCallers)
	{
		if (Value.DataTag.IsValid())
		{
			OutTags.AddTag(Value.DataTag);
		}
	}
}

bool UPDApplyGameplayEffectFragment::SupportsDeferredExecution() const
{
	return !bTrackUntilAbilityEnds;
}

bool UPDApplyGameplayEffectFragment::PrepareDeferredExecution(
	const FPDActionExecutionContext& Context,
	FString& OutError)
{
	DeferredEffectSpec = FGameplayEffectSpecHandle();
	if (!SupportsDeferredExecution())
	{
		OutError = TEXT("GA 종료까지 추적하는 Gameplay Effect는 지연 실행할 수 없습니다.");
		return false;
	}

	if (!Validate(OutError))
	{
		return false;
	}

	UAbilitySystemComponent* SourceAbilitySystem = Context.SourceAbilitySystem;
	if (!SourceAbilitySystem || !Context.IsAuthoritative() ||
		!IsValid(Context.SourceActor))
	{
		OutError = TEXT("Gameplay Effect Spec을 준비할 서버 Source 문맥이 없습니다.");
		return false;
	}

	// Instigator는 논리적 주체(ASC 소유자)다. 발사 시점에 잡아 두므로 사수의
	// 몸이 먼저 사라져도 투사체 폭발의 주체가 남는다.
	FGameplayEffectContextHandle EffectContext =
		SourceAbilitySystem->MakeEffectContext();
	AActor* EffectCauser = GetTypedOuter<AActor>();
	EffectContext.AddInstigator(
		SourceAbilitySystem->GetOwnerActor(),
		EffectCauser ? EffectCauser : Context.SourceActor);
	EffectContext.AddSourceObject(
		Context.EffectSourceObject ? Context.EffectSourceObject : this);

	DeferredEffectSpec = SourceAbilitySystem->MakeOutgoingSpec(
		EffectRecipe.EffectClass,
		EffectRecipe.EffectLevel,
		EffectContext);
	if (!DeferredEffectSpec.IsValid())
	{
		OutError = TEXT("지연 실행할 Gameplay Effect Spec 생성에 실패했습니다.");
		return false;
	}

	DeferredEffectSpec.Data->DynamicGrantedTags.AppendTags(
		EffectRecipe.DynamicGrantedTags);
	DeferredEffectSpec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage_Multiplier, Context.DamageMultiplier);
	DeferredEffectSpec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage_Penetration, Context.ArmorPenetration);
	if (Context.bHeadHit)
	{
		DeferredEffectSpec.Data->AddDynamicAssetTag(TAG_PD_Damage_Part_Head);
	}
	if (Context.bIgnoreArmor)
	{
		DeferredEffectSpec.Data->AddDynamicAssetTag(TAG_PD_Damage_IgnoreArmor);
	}
	if (Context.bExplosion)
	{
		DeferredEffectSpec.Data->AddDynamicAssetTag(TAG_PD_Damage_Type_Explosion);
	}
	for (const FPDSetByCallerValueStruct& Value : EffectRecipe.SetByCallers)
	{
		DeferredEffectSpec.Data->SetSetByCallerMagnitude(
			Value.DataTag,
			Value.DataTag == TAG_PD_Data_Damage
				? Value.Magnitude * Context.DamageMultiplier : Value.Magnitude);
	}

	OutError.Reset();
	return true;
}

bool UPDApplyGameplayEffectFragment::CanExecute(
	const FPDActionExecutionContext& Context,
	FString& OutError) const
{
	OutError.Reset();
	if (!Context.SourceAbilitySystem ||
		!Context.ResolveScopedAbilitySystem(ApplicationScope))
	{
		OutError = TEXT("Gameplay Effect를 적용할 Source 또는 Target ASC가 없습니다.");
		return false;
	}

	if (!Context.IsAuthoritative())
	{
		OutError = TEXT("Gameplay Effect 적용 권한이 없습니다.");
		return false;
	}

	if (!Context.Ability && !DeferredEffectSpec.IsValid())
	{
		OutError = TEXT("지연 실행할 Gameplay Effect Spec이 준비되지 않았습니다.");
		return false;
	}

	return true;
}

bool UPDApplyGameplayEffectFragment::Execute(
	const FPDActionExecutionContext& Context) const
{
	UAbilitySystemComponent* TargetAbilitySystem =
		Context.ResolveScopedAbilitySystem(ApplicationScope);
	if (Context.Ability)
	{
		return Context.Ability->ApplyGameplayEffectRecipe(
			EffectRecipe,
			Context,
			TargetAbilitySystem,
			bTrackUntilAbilityEnds);
	}

	if (!Context.SourceAbilitySystem || !TargetAbilitySystem ||
		!DeferredEffectSpec.IsValid() || !Context.IsAuthoritative())
	{
		return false;
	}

	// 준비한 Spec은 모든 대상이 함께 쓴다. 대상별 배율은 이 대상에게 줄 사본에만 곱한다.
	FGameplayEffectSpec Spec(*DeferredEffectSpec.Data.Get());
	if (Context.TargetDamageScale != 1.0f)
	{
		// 장비 공격력 몫(Data.Damage.Multiplier)도 같이 줄여 이 대상의 피해 전체에 배율이 걸리게 한다.
		// 카메라 흔들림도 같은 배율로 줄여 폭발 가장자리에서는 약하게 흔들린다.
		const auto Scale = [&Spec, &Context](FGameplayTag DamageTag)
		{
			Spec.SetSetByCallerMagnitude(DamageTag,
				Spec.GetSetByCallerMagnitude(DamageTag, false, 0.0f) * Context.TargetDamageScale);
		};
		Scale(TAG_PD_Data_Damage);
		Scale(TAG_PD_Data_Damage_Multiplier);
		Scale(TAG_PD_Data_Damage_HitShake);
	}
	if (TargetAbilitySystem == Context.SourceAbilitySystem)
	{
		Context.SourceAbilitySystem->ApplyGameplayEffectSpecToSelf(Spec);
	}
	else
	{
		Context.SourceAbilitySystem->ApplyGameplayEffectSpecToTarget(Spec, TargetAbilitySystem);
	}
	return true;
}
