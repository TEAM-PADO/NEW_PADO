#include "PDAIEquipmentComponent.h"

#include "PDAIEquipmentPreset.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_EquipmentStats.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Catalog/PDItemCatalogSubsystem.h"
#include "PADO/Item/Component/PDEquipmentVisualComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDAIEquipment, Log, All);

UPDAIEquipmentComponent::UPDAIEquipmentComponent()
	: EquippedItems(UPDInventoryComponent::EquipmentSlotCount, FPDItemContainer::UnlimitedWeight)
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool UPDAIEquipmentComponent::HasServerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority() && GetNetMode() != NM_Client;
}

void UPDAIEquipmentComponent::SetEquipmentPreset(UPDAIEquipmentPreset* NewPreset)
{
	// BlueprintAuthorityOnly는 블루프린트 호출만 막는다. C++ 호출도 서버에서만 받는다.
	if (!HasServerAuthority()) return;
	// 사망은 다시 적용될 기회가 없는 최종 상태다. 프리셋만 바뀌고 장착이 그대로 남지 않게 거부한다.
	if (const APDCharacterBase* Body = Cast<APDCharacterBase>(GetOwner()); Body && Body->IsDead())
	{
		UE_LOG(LogPDAIEquipment, Warning, TEXT("%s: 사망한 적의 장비 프리셋은 바꾸지 않습니다."), *GetNameSafe(Body));
		return;
	}
	UPDAIEquipmentPreset* PreviousPreset = EquipmentPreset;
	EquipmentPreset = NewPreset;
	// 실패하면 프리셋 값도 실제로 유지된 장착 상태와 맞춘다. 준비 전이면 새 프리셋을 나중에 적용한다.
	if (RefreshEquipment() == EPDAIEquipmentApplyResult::Failed)
	{
		EquipmentPreset = PreviousPreset;
	}
}

EPDAIEquipmentApplyResult UPDAIEquipmentComponent::RefreshEquipment()
{
	if (!HasServerAuthority()) return EPDAIEquipmentApplyResult::NotReady;
	APDCharacterBase* Body = Cast<APDCharacterBase>(GetOwner());
	// 죽은 뒤에는 새 착용 목록을 보내지 않는다. 시체 외형은 공용 사망 처리를 따른다.
	if (!Body || Body->IsDead()) return EPDAIEquipmentApplyResult::NotReady;
	UPDAbilitySystemComponent* ASC = Body->GetPDAbilitySystemComponent();
	if (!ASC || !ASC->GetAvatarActor()) return EPDAIEquipmentApplyResult::NotReady;
	const UPDItemCatalog* Catalog = UPDItemCatalogSubsystem::GetCatalog(this);
	if (!Catalog)
	{
		UE_LOG(LogPDAIEquipment, Error, TEXT("%s: 아이템 카탈로그가 없어 장비를 갱신하지 않았습니다."), *GetNameSafe(Body));
		return EPDAIEquipmentApplyResult::Failed;
	}

	TArray<FPDItemContainerEntry> Entries;
	BuildEntries(*Catalog, Entries);

	// 후보 목록이 통째로 검증될 때만 효과와 외형을 함께 바꾼다. 실패하면 이전 장착 상태를 유지한다.
	// 최초 적용에서 실패하면 이전 상태가 없으므로 방어 등급 0·장비 외형 없음으로 남는다.
	FPDItemContainer Candidate(UPDInventoryComponent::EquipmentSlotCount, FPDItemContainer::UnlimitedWeight);
	FString Error;
	if (!Candidate.TryRestore(Entries, *Catalog, Error))
	{
		UE_LOG(LogPDAIEquipment, Error, TEXT("%s: 장비 프리셋 %s를 장착 목록으로 만들지 못해 이전 장착 상태를 유지합니다: %s"),
			*GetNameSafe(Body), *GetNameSafe(EquipmentPreset), *Error);
		return EPDAIEquipmentApplyResult::Failed;
	}
	if (!ApplyStats(*ASC, Candidate, *Catalog))
	{
		UE_LOG(LogPDAIEquipment, Error, TEXT("%s: 장비 능력치를 적용하지 못해 이전 장착 상태를 유지합니다."), *GetNameSafe(Body));
		return EPDAIEquipmentApplyResult::Failed;
	}
	EquippedItems = MoveTemp(Candidate);
	if (UPDEquipmentVisualComponent* Visual = Body->GetEquipmentVisualComponent())
	{
		// 같은 목록이면 외형 컴포넌트가 아무것도 바꾸지 않는다. 복제도 이 컴포넌트가 맡는다.
		Visual->ServerShowEquipment(EquippedItems);
	}
	return EPDAIEquipmentApplyResult::Applied;
}

void UPDAIEquipmentComponent::BuildEntries(const UPDItemCatalog& Catalog, TArray<FPDItemContainerEntry>& OutEntries) const
{
	OutEntries.Reset();
	if (!EquipmentPreset) return;
	for (const int32 Slot : UPDAIEquipmentPreset::GetSlots())
	{
		const UPDItemDefinition* PresetDefinition = EquipmentPreset->GetDefinitionForSlot(Slot);
		if (!PresetDefinition) continue;

		// 프리셋 정의는 ItemId만 쓰고, 능력치와 외형은 카탈로그가 확정한 정의를 기준으로 한다.
		const FGameplayTag ItemId = PresetDefinition->ItemId;
		const UPDItemDefinition* Definition = Catalog.FindDefinition(ItemId);
		FString Error;
		if (!Definition)
		{
			UE_LOG(LogPDAIEquipment, Error, TEXT("%s: 장착칸 %d의 %s가 카탈로그에 없어 효과와 외형에서 제외합니다."),
				*GetNameSafe(GetOwner()), Slot, *ItemId.ToString());
			continue;
		}
		if (!UPDAIEquipmentPreset::CanUseInSlot(*Definition, Slot, Error))
		{
			UE_LOG(LogPDAIEquipment, Error, TEXT("%s: %s 효과와 외형에서 제외합니다."), *GetNameSafe(GetOwner()), *Error);
			continue;
		}

		// 같은 슬롯에 같은 아이템을 다시 적용하면 기존 InstanceId를 유지해 외형 목록이 바뀌지 않게 한다.
		const FPDItemInstance* Existing = EquippedItems.FindBySlot(Slot);
		FPDItemContainerEntry& Entry = OutEntries.AddDefaulted_GetRef();
		Entry.SlotIndex = Slot;
		Entry.Item = Existing && Existing->ItemId == ItemId ? *Existing : FPDItemInstance::MakeNew(ItemId, 1);
	}
}

bool UPDAIEquipmentComponent::ApplyStats(UPDAbilitySystemComponent& ASC, const FPDItemContainer& Equipment,
	const UPDItemCatalog& Catalog)
{
	// 플레이어 장비와 같은 합산 규칙: 같은 속성·연산은 덧셈은 더하고 곱셈은 곱한다.
	TArray<FPDEquipmentStatModifier> Stats;
	for (const FPDItemContainerEntry& Entry : Equipment.GetEntries())
	{
		const UPDItemDefinition* Definition = Catalog.FindDefinition(Entry.Item.ItemId);
		const UPDItemEquipmentTrait* Trait = Definition ? Definition->FindTrait<UPDItemEquipmentTrait>() : nullptr;
		if (!Trait) continue;
		for (const FPDEquipmentStatModifier& Mod : Trait->StatModifiers)
		{
			FPDEquipmentStatModifier* Existing = Stats.FindByPredicate([&Mod](const FPDEquipmentStatModifier& Candidate)
			{
				return Candidate.Attribute == Mod.Attribute && Candidate.Operation == Mod.Operation;
			});
			if (!Existing) Stats.Add(Mod);
			else if (Mod.Operation == EGameplayModOp::Additive) Existing->Magnitude += Mod.Magnitude;
			else Existing->Magnitude *= Mod.Magnitude;
		}
	}

	// 다른 ASC에 걸어 둔 효과가 있으면 먼저 정리한다. AI의 ASC는 바뀌지 않지만 방어적으로 둔다.
	if (StatAbilitySystem.Get() != &ASC) ClearStats();
	StatAbilitySystem = &ASC;

	const bool bStatEffectActive = ASC.GetActiveGameplayEffect(StatHandle) != nullptr;
	// 같은 능력치이고 효과가 살아 있으면(또는 둘 다 비었으면) 다시 적용하지 않는다.
	if (Stats == AppliedStats && (Stats.IsEmpty() || bStatEffectActive)) return true;

	if (Stats.IsEmpty())
	{
		ASC.RemoveActiveGameplayEffect(StatHandle);
		StatHandle.Invalidate();
		AppliedStats.Reset();
		return true;
	}

	// 지원 속성은 항등값(덧셈 0, 곱셈 1)으로 채운 뒤 착용 합계를 덮어쓴다.
	TMap<FGameplayTag, float> Magnitudes;
	for (const FGameplayAttribute& Attribute : UPDGE_EquipmentStats::GetSupportedAttributes())
	{
		Magnitudes.Add(UPDGE_EquipmentStats::GetMagnitudeTag(Attribute, EGameplayModOp::Additive), 0.0f);
		Magnitudes.Add(UPDGE_EquipmentStats::GetMagnitudeTag(Attribute, EGameplayModOp::Multiplicitive), 1.0f);
	}
	for (const FPDEquipmentStatModifier& Mod : Stats)
	{
		const FGameplayTag Tag = UPDGE_EquipmentStats::GetMagnitudeTag(Mod.Attribute, Mod.Operation);
		if (Tag.IsValid()) Magnitudes.Add(Tag, Mod.Magnitude);
	}

	if (bStatEffectActive)
	{
		// 효과 하나의 값만 바꾼다. 두 효과가 동시에 걸리지 않는다.
		ASC.UpdateActiveGameplayEffectSetByCallerMagnitudes(StatHandle, Magnitudes);
	}
	else
	{
		FGameplayEffectContextHandle Context = ASC.MakeEffectContext();
		Context.AddSourceObject(this);
		const FGameplayEffectSpecHandle Spec = ASC.MakeOutgoingSpec(UPDGE_EquipmentStats::StaticClass(), 1.0f, Context);
		if (!Spec.IsValid()) return false;
		for (const TPair<FGameplayTag, float>& Magnitude : Magnitudes)
		{
			Spec.Data->SetSetByCallerMagnitude(Magnitude.Key, Magnitude.Value);
		}
		const FActiveGameplayEffectHandle NewHandle = ASC.ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
		if (!NewHandle.IsValid()) return false;
		StatHandle = NewHandle;
	}
	AppliedStats = MoveTemp(Stats);
	return true;
}

void UPDAIEquipmentComponent::ClearStats()
{
	if (UPDAbilitySystemComponent* ASC = StatAbilitySystem.Get())
	{
		ASC->RemoveActiveGameplayEffect(StatHandle);
	}
	StatHandle.Invalidate();
	AppliedStats.Reset();
	StatAbilitySystem.Reset();
}

void UPDAIEquipmentComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HasServerAuthority()) ClearStats();
	Super::EndPlay(EndPlayReason);
}
