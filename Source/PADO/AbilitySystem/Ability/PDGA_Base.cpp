#include "PADO/AbilitySystem/Ability/PDGA_Base.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Definition/PDAbilityDefinition.h"
#include "PADO/AbilitySystem/Effect/PDGE_ActionCooldown.h"
#include "PADO/AbilitySystem/Fragment/PDActionExecutionContext.h"
#include "PADO/AbilitySystem/Fragment/PDActionFragment.h"
#include "PADO/AbilitySystem/Struct/PDGameplayEffectRecipeStruct.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDActionHook, Log, All);
DEFINE_LOG_CATEGORY_STATIC(LogPDAbilityBase, Log, All);

namespace
{
	/**
	 * 서버 쿨다운 확인에서 끝난 것으로 보는 남은 시간이다(초). 서버의 쿨다운 GE는 요청이
	 * 도착한 시점에 시작하므로, 조종하는 머신이 자기 쿨다운이 끝나 다시 보낸 요청이 도착할
	 * 때 서버 쪽에는 지연의 흔들림만큼 남아 있을 수 있다.
	 */
	constexpr float ServerCooldownLatencyAllowance = 0.5f;

	void AddCooldownFailureTag(FGameplayTagContainer* OptionalRelevantTags)
	{
		const FGameplayTag& FailCooldownTag =
			UAbilitySystemGlobals::Get().ActivateFailCooldownTag;
		if (OptionalRelevantTags && FailCooldownTag.IsValid())
		{
			OptionalRelevantTags->AddTag(FailCooldownTag);
		}
	}
}

UPDGA_Base::UPDGA_Base()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
}

bool UPDGA_Base::ValidateDefinitionContract(
	const UPDAbilityDefinition& Definition,
	FString& OutError) const
{
	OutError.Reset();
	for (const FPDActionHookStruct& Hook : Definition.ActionHooks)
	{
		if (!SupportedActionHooks.HasTagExact(Hook.HookTag))
		{
			OutError = FString::Printf(
				TEXT("Ability '%s'가 Action Hook '%s'를 지원하지 않습니다."),
				*GetClass()->GetName(),
				*Hook.HookTag.ToString());
			return false;
		}
	}

	for (const FGameplayTag& RequiredHook : RequiredActionHooks)
	{
		if (!Definition.FindActionHook(RequiredHook))
		{
			OutError = FString::Printf(
				TEXT("Ability '%s'에 필요한 Action Hook '%s'가 없습니다."),
				*GetClass()->GetName(),
				*RequiredHook.ToString());
			return false;
		}
	}

	return true;
}

bool UPDGA_Base::CanActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	const UPDAbilityDefinition* Definition = nullptr;
	if (!ResolveDefinitionForSpec(Handle, ActorInfo, Definition))
	{
		return false;
	}

	if (!Super::CanActivateAbility(
		Handle,
		ActorInfo,
		SourceTags,
		TargetTags,
		OptionalRelevantTags))
	{
		return false;
	}

	// 필수 Fragment의 전제 조건을 활성화 전에 본다. 소유 클라이언트가 예측할 때
	// 같은 판정을 하므로, 서버가 거부할 발사를 미리 걸러 헛연출을 줄인다.
	return !GatesActivationOnPredictedState() ||
		PassesPredictedStateGate(*Definition, Handle, ActorInfo);
}

bool UPDGA_Base::GatesActivationOnPredictedState() const
{
	return true;
}

bool UPDGA_Base::UsesLocalTriggerInput() const
{
	return false;
}

bool UPDGA_Base::PassesPredictedStateGate(
	const UPDAbilityDefinition& Definition,
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo) const
{
	UAbilitySystemComponent* AbilitySystem =
		ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	if (!AbilitySystem)
	{
		return true;
	}

	const FGameplayAbilitySpec* Spec =
		AbilitySystem->FindAbilitySpecFromHandle(Handle);

	FPDActionExecutionContext GateContext;
	GateContext.SourceAbilitySystem = AbilitySystem;
	GateContext.SourceActor = ActorInfo->AvatarActor.Get();
	GateContext.EffectSourceObject = Spec ? Spec->SourceObject.Get() : nullptr;
	GateContext.ExecutionScope = AbilitySystem->IsOwnerActorAuthoritative()
		? EPDActionExecutionScope::Authority
		: EPDActionExecutionScope::Predicting;

	for (const FPDActionHookStruct& Hook : Definition.ActionHooks)
	{
		for (const UPDActionFragment* Fragment : Hook.Fragments)
		{
			// 대상이 아직 없으므로 Source 기준 필수 Fragment만 본다.
			if (!IsValid(Fragment) || !Fragment->bRequired ||
				Fragment->ApplicationScope != EPDActionScope::Source)
			{
				continue;
			}

			FString GateError;
			if (!Fragment->CanActivateWithPredictedState(GateContext, GateError))
			{
				return false;
			}
		}
	}

	return true;
}

bool UPDGA_Base::CheckCooldown(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	// CDO에 CooldownGameplayEffectClass를 둔 파생 GA도 계속 동작하게 둔다.
	if (!Super::CheckCooldown(Handle, ActorInfo, OptionalRelevantTags))
	{
		return false;
	}

	const UPDAbilityDefinition* Definition = nullptr;
	if (!ResolveDefinitionForSpec(Handle, ActorInfo, Definition) ||
		!Definition->ActionCooldown.IsEnabled())
	{
		return true;
	}

	// 다른 머신이 조종하는 요청은 그 머신이 자기 시계로 이미 판정했다. 서버의
	// 쿨다운은 요청이 도착한 시점에 시작해 한 박자 늦게 끝나므로, 여기서 다시
	// 막으면 지연만큼 정상 요청을 거부하게 된다.
	// 서버 확인을 켠 Action(캐릭터 능력 등)만 예외로, 서버가 자기 쿨다운 GE로 다시 본다.
	const FGameplayTag& CooldownTag = Definition->ActionCooldown.CooldownTag;
	if (!ActorInfo || !ActorInfo->IsLocallyControlled())
	{
		if (!ActorInfo || !ActorInfo->IsNetAuthority() ||
			!Definition->ActionCooldown.bEnforceOnServer)
		{
			return true;
		}

		const UPDAbilitySystemComponent* ServerAbilitySystem =
			Cast<UPDAbilitySystemComponent>(ActorInfo->AbilitySystemComponent.Get());
		const float Remaining = ServerAbilitySystem
			? ServerAbilitySystem->GetActionCooldownRemaining(CooldownTag)
			: 0.0f;
		if (Remaining <= ServerCooldownLatencyAllowance)
		{
			return true;
		}

		AddCooldownFailureTag(OptionalRelevantTags);
		return false;
	}

	const UAbilitySystemComponent* AbilitySystem =
		ActorInfo->AbilitySystemComponent.Get();
	const UPDAbilitySystemComponent* PDAbilitySystem =
		Cast<UPDAbilitySystemComponent>(AbilitySystem);
	const bool bCoolingDown = PDAbilitySystem
		? PDAbilitySystem->IsLocalActionCooldownActive(CooldownTag)
		: AbilitySystem && AbilitySystem->HasMatchingGameplayTag(CooldownTag);
	if (!bCoolingDown)
	{
		return true;
	}

	AddCooldownFailureTag(OptionalRelevantTags);
	return false;
}

void UPDGA_Base::ApplyCooldown(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	Super::ApplyCooldown(Handle, ActorInfo, ActivationInfo);

	const UPDAbilityDefinition* Definition = nullptr;
	if (!ResolveDefinitionForSpec(Handle, ActorInfo, Definition) ||
		!Definition->ActionCooldown.IsEnabled())
	{
		return;
	}

	FGameplayEffectSpecHandle CooldownSpec = MakeOutgoingGameplayEffectSpec(
		Handle,
		ActorInfo,
		ActivationInfo,
		UPDGE_ActionCooldown::StaticClass(),
		GetAbilityLevel(Handle, ActorInfo));
	if (!CooldownSpec.IsValid())
	{
		return;
	}

	// 점유할 슬롯과 지속시간을 Spec에 실어 보낸다. 그래서 Action마다 GE 에셋을
	// 따로 만들지 않아도 된다. 이 GE는 다른 머신에 보여 줄 상태다.
	CooldownSpec.Data->DynamicGrantedTags.AddTag(
		Definition->ActionCooldown.CooldownTag);
	CooldownSpec.Data->SetSetByCallerMagnitude(
		TAG_PD_Data_Cooldown_Duration,
		Definition->ActionCooldown.Duration);
	ApplyGameplayEffectSpecToOwner(
		Handle,
		ActorInfo,
		ActivationInfo,
		CooldownSpec);

	// 판정은 조종하는 머신이 자기가 시작한 시각으로 한다. GE가 예측 적용되지
	// 않는 경우(예측 창 밖의 Commit)에도 같은 기록이 남는다.
	UPDAbilitySystemComponent* PDAbilitySystem = ActorInfo
		? Cast<UPDAbilitySystemComponent>(ActorInfo->AbilitySystemComponent.Get())
		: nullptr;
	if (PDAbilitySystem && ActorInfo->IsLocallyControlled())
	{
		const FGameplayTag CooldownTag = Definition->ActionCooldown.CooldownTag;
		PDAbilitySystem->BeginLocalActionCooldown(
			CooldownTag,
			Definition->ActionCooldown.Duration);

		// 서버 확인을 켠 Action은 서버가 이 활성화를 거부할 수 있다. 거부되면 먼저 시작한
		// 쿨다운도 되돌린다. 그대로 두면 실제로 쓰지 못한 능력이 쿨다운에 묶인다.
		FPredictionKey ActivationKey = ActivationInfo.GetActivationPredictionKey();
		if (Definition->ActionCooldown.bEnforceOnServer &&
			!ActorInfo->IsNetAuthority() &&
			ActivationKey.IsValidKey())
		{
			TWeakObjectPtr<UPDAbilitySystemComponent> WeakAbilitySystem(PDAbilitySystem);
			ActivationKey.NewRejectedDelegate().BindLambda(
				[WeakAbilitySystem, CooldownTag]()
				{
					if (UPDAbilitySystemComponent* RejectedAbilitySystem =
						WeakAbilitySystem.Get())
					{
						RejectedAbilitySystem->ClearLocalActionCooldown(CooldownTag);
					}
				});
		}
	}
}

void UPDGA_Base::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	const UPDAbilityDefinition* Definition = nullptr;
	FString ResolveError;
	if (!ResolveDefinitionForSpec(Handle, ActorInfo, Definition, &ResolveError))
	{
		// 조용히 끝나면 입력이 먹지 않는 이유를 로그에서 찾을 수 없다.
		UE_LOG(
			LogPDAbilityBase,
			Warning,
			TEXT("'%s'를 활성화하지 못하고 끝냅니다: %s"),
			*GetName(),
			*ResolveError);
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	ActiveDefinition = const_cast<UPDAbilityDefinition*>(Definition);
	TrackedActiveEffects.Reset();
	ExecutionChargeAlpha = 1.0f;

	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}

void UPDGA_Base::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility,
	bool bWasCancelled)
{
	if (ActorInfo && ActorInfo->AbilitySystemComponent.IsValid() &&
		ActorInfo->AbilitySystemComponent->IsOwnerActorAuthoritative())
	{
		for (const FPDTrackedActiveEffect& TrackedEffect : TrackedActiveEffects)
		{
			if (TrackedEffect.TargetAbilitySystem.IsValid() &&
				TrackedEffect.EffectHandle.IsValid())
			{
				TrackedEffect.TargetAbilitySystem->RemoveActiveGameplayEffect(
					TrackedEffect.EffectHandle);
			}
		}
	}

	TrackedActiveEffects.Reset();
	ActiveDefinition = nullptr;
	ExecutionChargeAlpha = 1.0f;

	Super::EndAbility(
		Handle,
		ActorInfo,
		ActivationInfo,
		bReplicateEndAbility,
		bWasCancelled);
}

void UPDGA_Base::AddSupportedActionHook(FGameplayTag HookTag)
{
	if (HookTag.IsValid())
	{
		SupportedActionHooks.AddTag(HookTag);
	}
}

void UPDGA_Base::AddRequiredActionHook(FGameplayTag HookTag)
{
	if (HookTag.IsValid())
	{
		SupportedActionHooks.AddTag(HookTag);
		RequiredActionHooks.AddTag(HookTag);
	}
}

void UPDGA_Base::ResetActionHookContract()
{
	SupportedActionHooks.Reset();
	RequiredActionHooks.Reset();
}

bool UPDGA_Base::ExecuteActionHook(
	FGameplayTag HookTag,
	UAbilitySystemComponent* TargetAbilitySystem,
	AActor* TargetActor,
	const FHitResult* HitResult,
	const FHitResult* ShotResult)
{
	const FPDActionHookStruct* Hook = ActiveDefinition
		? ActiveDefinition->FindActionHook(HookTag)
		: nullptr;
	if (!GetAbilitySystemComponentFromActorInfo() || !Hook)
	{
		return false;
	}

	return ExecuteHookFragments(
		HookTag,
		*Hook,
		MakeHookContext(TargetAbilitySystem, TargetActor, HitResult, ShotResult));
}

FPDActionExecutionContext UPDGA_Base::MakeHookContext(
	UAbilitySystemComponent* TargetAbilitySystem,
	AActor* TargetActor,
	const FHitResult* HitResult,
	const FHitResult* ShotResult) const
{
	FPDActionExecutionContext Context;
	Context.Ability = const_cast<UPDGA_Base*>(this);
	Context.SourceAbilitySystem = GetAbilitySystemComponentFromActorInfo();
	Context.TargetAbilitySystem = TargetAbilitySystem;
	Context.SourceActor = GetAvatarActorFromActorInfo();
	Context.TargetActor = TargetActor;
	Context.EffectSourceObject = GetCurrentSourceObject();
	Context.InputChargeAlpha = ExecutionChargeAlpha;
	Context.ExecutionScope = Context.IsAuthoritative()
		? EPDActionExecutionScope::Authority
		: EPDActionExecutionScope::Predicting;
	if (HitResult)
	{
		Context.HitResult = *HitResult;
		Context.bHasHitResult = true;
	}
	if (ShotResult)
	{
		Context.ShotResult = *ShotResult;
		Context.bHasShotResult = true;
	}
	return Context;
}

bool UPDGA_Base::ExecuteHookFragments(
	FGameplayTag HookTag,
	const FPDActionHookStruct& Hook,
	const FPDActionExecutionContext& Context)
{
	if (!Context.SourceAbilitySystem)
	{
		return false;
	}

	AActor* TargetActor = Context.TargetActor;
	TArray<const UPDActionFragment*, TInlineAllocator<8>> ExecutableFragments;
	for (const UPDActionFragment* Fragment : Hook.Fragments)
	{
		if (!IsValid(Fragment))
		{
			UE_LOG(
				LogPDActionHook,
				Warning,
				TEXT("Hook '%s'에 비어 있는 Fragment가 있어 실행을 중단했습니다."),
				*HookTag.ToString());
			return false;
		}

		// 예측 실행은 되돌릴 수 있는 것만, 연출 전용 실행은 연출만, 결과 전용
		// 실행은 결과만 돌린다. 여기서 한 번에 거르므로 Fragment마다 권한 분기를
		// 두지 않는다.
		if (!Context.AllowsFragment(*Fragment))
		{
			continue;
		}

		FString ExecutionError;
		if (Fragment->CanExecute(Context, ExecutionError))
		{
			ExecutableFragments.Add(Fragment);
		}
		else if (Fragment->bRequired)
		{
			UE_LOG(
				LogPDActionHook,
				Warning,
				TEXT("Hook '%s'의 필수 Fragment '%s'가 대상 '%s'에서 실행 조건을 ")
				TEXT("만족하지 못해 Hook 전체를 취소했습니다: %s"),
				*HookTag.ToString(),
				*GetNameSafe(Fragment),
				*GetNameSafe(TargetActor),
				*ExecutionError);
			return false;
		}
	}

	for (const UPDActionFragment* Fragment : ExecutableFragments)
	{
		if (!Fragment->Execute(Context) && Fragment->bRequired)
		{
			UE_LOG(
				LogPDActionHook,
				Warning,
				TEXT("Hook '%s'의 필수 Fragment '%s'가 대상 '%s'에서 실행에 실패해 ")
				TEXT("남은 Fragment를 중단했습니다."),
				*HookTag.ToString(),
				*GetNameSafe(Fragment),
				*GetNameSafe(TargetActor));
			return false;
		}
	}

	return true;
}

const UPDAbilityDefinition* UPDGA_Base::GetActiveDefinition() const
{
	return ActiveDefinition;
}

void UPDGA_Base::SetExecutionChargeAlpha(float ChargeAlpha)
{
	ExecutionChargeAlpha = FMath::Clamp(ChargeAlpha, 0.0f, 1.0f);
}

float UPDGA_Base::GetExecutionChargeAlpha() const
{
	return ExecutionChargeAlpha;
}

bool UPDGA_Base::ApplyGameplayEffectRecipe(
	const FPDGameplayEffectRecipeStruct& Recipe,
	const FPDActionExecutionContext& Context,
	UAbilitySystemComponent* TargetAbilitySystem,
	bool bTrackUntilAbilityEnds)
{
	UAbilitySystemComponent* SourceAbilitySystem =
		GetAbilitySystemComponentFromActorInfo();
	if (Context.Ability != this ||
		Context.SourceAbilitySystem != SourceAbilitySystem ||
		!TargetAbilitySystem ||
		!Context.IsAuthoritative())
	{
		return false;
	}

	const FGameplayEffectSpecHandle SpecHandle = MakeEffectSpec(Recipe, Context);
	if (!SpecHandle.IsValid())
	{
		return false;
	}

	FActiveGameplayEffectHandle ActiveHandle;
	if (TargetAbilitySystem == SourceAbilitySystem)
	{
		ActiveHandle = SourceAbilitySystem->ApplyGameplayEffectSpecToSelf(
			*SpecHandle.Data.Get());
	}
	else
	{
		ActiveHandle = SourceAbilitySystem->ApplyGameplayEffectSpecToTarget(
			*SpecHandle.Data.Get(),
			TargetAbilitySystem);
	}

	if (bTrackUntilAbilityEnds && ActiveHandle.IsValid())
	{
		FPDTrackedActiveEffect& TrackedEffect =
			TrackedActiveEffects.AddDefaulted_GetRef();
		TrackedEffect.TargetAbilitySystem = TargetAbilitySystem;
		TrackedEffect.EffectHandle = ActiveHandle;
	}

	return true;
}

bool UPDGA_Base::ResolveDefinitionForSpec(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const UPDAbilityDefinition*& OutDefinition,
	FString* OutError) const
{
	OutDefinition = nullptr;
	if (!ActorInfo || !ActorInfo->AbilitySystemComponent.IsValid())
	{
		if (OutError)
		{
			*OutError = TEXT("AbilityActorInfo 또는 AbilitySystemComponent가 없습니다.");
		}
		return false;
	}

	const FGameplayAbilitySpec* Spec =
		ActorInfo->AbilitySystemComponent->FindAbilitySpecFromHandle(Handle);
	if (!Spec || !Spec->SourceObject.IsValid())
	{
		if (OutError)
		{
			*OutError = TEXT("정확한 AbilitySpec 또는 SourceObject를 찾지 못했습니다.");
		}
		return false;
	}

	// Grant 시점에 검증을 마쳤고 Grant 중에는 Definition을 교체할 수 없다.
	if (!UPDAbilitySystemComponent::GetDefinitionFromSource(
		Spec->SourceObject.Get(),
		OutDefinition,
		OutError))
	{
		return false;
	}

	if (OutDefinition->GetAbilityClass() != GetClass())
	{
		if (OutError)
		{
			*OutError = TEXT("Definition에 고정된 Ability와 실행 중인 Ability 클래스가 다릅니다.");
		}
		return false;
	}

	return true;
}

FGameplayEffectSpecHandle UPDGA_Base::MakeEffectSpec(
	const FPDGameplayEffectRecipeStruct& Recipe,
	const FPDActionExecutionContext& ExecutionContext) const
{
	const float DamageMultiplier = ExecutionContext.DamageMultiplier * ExecutionContext.TargetDamageScale;
	UAbilitySystemComponent* AbilitySystem =
		GetAbilitySystemComponentFromActorInfo();
	if (!AbilitySystem || !Recipe.EffectClass)
	{
		return FGameplayEffectSpecHandle();
	}

	// Instigator는 논리적 주체(ASC 소유자), EffectCauser는 물리적 원인이다.
	// Source가 아이템 같은 액터의 컴포넌트면 그 액터가 원인이고, 없으면 아바타다.
	UObject* SourceObject = GetCurrentSourceObject();
	const UActorComponent* SourceComponent = Cast<UActorComponent>(SourceObject);
	AActor* EffectCauser = SourceComponent
		? SourceComponent->GetOwner()
		: Cast<AActor>(SourceObject);
	if (!EffectCauser)
	{
		EffectCauser = GetAvatarActorFromActorInfo();
	}

	FGameplayEffectContextHandle Context = AbilitySystem->MakeEffectContext();
	Context.AddInstigator(AbilitySystem->GetOwnerActor(), EffectCauser);
	Context.AddSourceObject(SourceObject);
	if (ExecutionContext.bHasHitResult)
	{
		Context.AddHitResult(ExecutionContext.HitResult, true);
	}

	FGameplayEffectSpecHandle SpecHandle = AbilitySystem->MakeOutgoingSpec(
		Recipe.EffectClass,
		Recipe.EffectLevel,
		Context);
	if (!SpecHandle.IsValid())
	{
		return FGameplayEffectSpecHandle();
	}

	SpecHandle.Data->DynamicGrantedTags.AppendTags(Recipe.DynamicGrantedTags);
	SpecHandle.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage_Multiplier, DamageMultiplier);
	SpecHandle.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage_Penetration, ExecutionContext.ArmorPenetration);
	if (ExecutionContext.bHeadHit)
	{
		SpecHandle.Data->AddDynamicAssetTag(TAG_PD_Damage_Part_Head);
	}
	if (ExecutionContext.bIgnoreArmor)
	{
		SpecHandle.Data->AddDynamicAssetTag(TAG_PD_Damage_IgnoreArmor);
	}
	if (ExecutionContext.bExplosion)
	{
		SpecHandle.Data->AddDynamicAssetTag(TAG_PD_Damage_Type_Explosion);
	}
	// Recipe가 자기 값을 직접 들고 있으므로 같은 태그라도 GE마다 다른 값을 넣을 수 있다.
	for (const FPDSetByCallerValueStruct& Value : Recipe.SetByCallers)
	{
		SpecHandle.Data->SetSetByCallerMagnitude(Value.DataTag,
			Value.DataTag == TAG_PD_Data_Damage ? Value.Magnitude * DamageMultiplier : Value.Magnitude);
	}

	return SpecHandle;
}
