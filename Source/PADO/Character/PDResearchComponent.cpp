#include "PADO/Character/PDResearchComponent.h"

#include "Engine/DataTable.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_ResearchStats.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Inventory/PDInventoryComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDResearch, Log, All);

const FName UPDResearchComponent::CapacityBonusSource(TEXT("Research"));

UPDResearchComponent::UPDResearchComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

const TArray<FPDResearchEffect>& UPDResearchComponent::GetEffects()
{
	using enum EPDResearchTarget;
	static const TArray<FPDResearchEffect> Effects = {
		{ TEXT("Research_MaxHealth"), Attribute, UPDHealthAttributeSet::GetMaxHealthAttribute(), TAG_PD_Data_Research_MaxHealth, 1.0f },
		{ TEXT("Research_HealAmount"), Attribute, UPDCombatAttributeSet::GetHealAmountBonusAttribute(), TAG_PD_Data_Research_HealAmount, 1.0f },
		{ TEXT("Research_HealTime"), Attribute, UPDCombatAttributeSet::GetHealTimeReductionAttribute(), TAG_PD_Data_Research_HealTime, -1.0f },
		{ TEXT("Research_GunDamage"), Attribute, UPDCombatAttributeSet::GetGunDamageBonusAttribute(), TAG_PD_Data_Research_GunDamage, 1.0f },
		{ TEXT("Research_ReloadTime"), Attribute, UPDCombatAttributeSet::GetReloadTimeReductionAttribute(), TAG_PD_Data_Research_ReloadTime, -1.0f },
		// 표는 미터다. 속성은 언리얼 단위(cm)다.
		{ TEXT("Research_RunNoise"), Attribute, UPDCombatAttributeSet::GetRunNoiseRadiusReductionAttribute(), TAG_PD_Data_Research_RunNoise, -100.0f },
		{ TEXT("Research_InventorySlots"), BaseSlots, FGameplayAttribute(), FGameplayTag(), 1.0f },
		{ TEXT("Research_CarryWeight"), BaseWeight, FGameplayAttribute(), FGameplayTag(), 1.0f },
	};
	return Effects;
}

void UPDResearchComponent::BeginPlay()
{
	Super::BeginPlay();
	RefreshServiceBinding();
}

void UPDResearchComponent::RefreshServiceBinding()
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	UPDServiceComponent* Service = UPDServiceComponent::Find(GetOwner<APlayerState>());
	if (Service != BoundService.Get())
	{
		BindService(Service);
	}
}

void UPDResearchComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindService();
	Super::EndPlay(EndPlayReason);
}

void UPDResearchComponent::BindService(UPDServiceComponent* Service)
{
	UnbindService();
	if (!Service)
	{
		return;
	}
	BoundService = Service;
	ServiceChangedHandle = Service->OnRuntimeChanged.AddUObject(this, &UPDResearchComponent::RefreshEffects);
	RefreshEffects();
}

void UPDResearchComponent::UnbindService()
{
	if (UPDServiceComponent* Service = BoundService.Get())
	{
		Service->OnRuntimeChanged.Remove(ServiceChangedHandle);
	}
	BoundService.Reset();
	ServiceChangedHandle.Reset();
}

int32 UPDResearchComponent::GetResearchLevel(FName ResearchId) const
{
	const UPDServiceComponent* Service = BoundService.Get();
	return Service ? FMath::Max(0, Service->GetRuntimeState().GetResearchLevel(ResearchId)) : 0;
}

float UPDResearchComponent::ValueOf(const FPDResearchEffect& Effect, const UDataTable& Table) const
{
	const FPDServiceResearchData* Row = Table.FindRow<FPDServiceResearchData>(Effect.ResearchId, TEXT("Research"), false);
	const int32 Level = GetResearchLevel(Effect.ResearchId);
	return Row && Level > 0 && !Row->Values.IsEmpty()
		? Row->Values[FMath::Min(Level, Row->Values.Num()) - 1] * Effect.Scale
		: 0.0f;
}

void UPDResearchComponent::RefreshEffects()
{
	// 단계를 읽을 서비스가 없으면(컨트롤러가 없는 플레이어) 걸 것이 없다. ASC가 아직 초기화되지 않았으면
	// (PlayerState 생성 중 주인이 정해질 때) 효과를 만들 수 없다. 몸이 ASC에 연결될 때 다시 불린다.
	APDPlayerState* PlayerState = GetOwner<APDPlayerState>();
	UPDAbilitySystemComponent* AbilitySystem = PlayerState ? PlayerState->GetPDAbilitySystemComponent() : nullptr;
	const UPDServiceComponent* Service = BoundService.Get();
	if (!AbilitySystem || !PlayerState->HasAuthority() || !Service || !AbilitySystem->AbilityActorInfo.IsValid())
	{
		return;
	}
	const UDataTable* Table = Service->GetServiceResearch();
	if (!Table)
	{
		UE_LOG(LogPDResearch, Error, TEXT("연구 표를 찾지 못했습니다."));
		return;
	}

	TMap<FGameplayTag, float> Magnitudes;
	int32 BonusSlots = 0;
	float BonusWeight = 0.0f;
	for (const FPDResearchEffect& Effect : GetEffects())
	{
		const float Value = ValueOf(Effect, *Table);
		switch (Effect.Target)
		{
		case EPDResearchTarget::Attribute: Magnitudes.Add(Effect.MagnitudeTag, Value); break;
		case EPDResearchTarget::BaseSlots: BonusSlots = FMath::RoundToInt(Value); break;
		case EPDResearchTarget::BaseWeight: BonusWeight = Value; break;
		}
	}

	// 리스폰은 모든 효과를 지우므로 그때는 새로 건다. 걸려 있으면 값만 바꾼다.
	if (!AbilitySystem->GetActiveGameplayEffect(EffectHandle))
	{
		FGameplayEffectContextHandle Context = AbilitySystem->MakeEffectContext();
		Context.AddSourceObject(this);
		const FGameplayEffectSpecHandle Spec = AbilitySystem->MakeOutgoingSpec(UPDGE_ResearchStats::StaticClass(), 1.0f, Context);
		if (!Spec.IsValid())
		{
			UE_LOG(LogPDResearch, Error, TEXT("연구 효과 Spec을 만들지 못했습니다."));
			return;
		}
		for (const TPair<FGameplayTag, float>& Magnitude : Magnitudes)
		{
			Spec.Data->SetSetByCallerMagnitude(Magnitude.Key, Magnitude.Value);
		}
		EffectHandle = AbilitySystem->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
		AppliedMagnitudes = Magnitudes;
	}
	else if (!Magnitudes.OrderIndependentCompareEqual(AppliedMagnitudes))
	{
		AbilitySystem->UpdateActiveGameplayEffectSetByCallerMagnitudes(EffectHandle, Magnitudes);
		AppliedMagnitudes = Magnitudes;
	}

	if (UPDInventoryComponent* Inventory = PlayerState->GetInventoryComponent())
	{
		Inventory->ServerSetBaseCapacityBonus(CapacityBonusSource, BonusSlots, BonusWeight);
	}
}
