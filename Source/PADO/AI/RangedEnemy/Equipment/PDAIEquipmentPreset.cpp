#include "PDAIEquipmentPreset.h"

#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemEquipmentTrait.h"
#include "PADO/Item/Trait/PDItemEquipmentVisualTrait.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

const UPDItemDefinition* UPDAIEquipmentPreset::GetDefinitionForSlot(const int32 Slot) const
{
	switch (Slot)
	{
	case HelmetSlot: return Helmet;
	case VestSlot: return Vest;
	case BackpackSlot: return Backpack;
	default: return nullptr;
	}
}

TConstArrayView<int32> UPDAIEquipmentPreset::GetSlots()
{
	static constexpr int32 Slots[] = { HelmetSlot, VestSlot, BackpackSlot };
	return Slots;
}

bool UPDAIEquipmentPreset::CanUseInSlot(const UPDItemDefinition& Definition, const int32 Slot, FString& OutError)
{
	OutError.Reset();
	if (!Definition.ItemId.IsValid())
	{
		OutError = FString::Printf(TEXT("%s에 ItemId가 없습니다."), *Definition.GetName());
		return false;
	}
	// 슬롯별 장비 종류는 플레이어 장착칸 배치와 같다.
	const EPDEquipmentType Expected = UPDInventoryComponent::GetEquipmentSlotType(Slot);
	const UPDItemEquipmentTrait* Equipment = Definition.FindTrait<UPDItemEquipmentTrait>();
	if (!Equipment || Equipment->SlotType != Expected)
	{
		OutError = FString::Printf(TEXT("%s는 장착칸 %d의 장비 종류가 아닙니다."), *Definition.ItemId.ToString(), Slot);
		return false;
	}
	// AI 장착 경로는 StatModifiers만 적용한다. 장착 중 효과·패시브가 필요한 장비는 아직 지원하지 않는다.
	if (!Equipment->EquippedEffects.IsEmpty() || !Equipment->PassiveAbilities.IsEmpty())
	{
		OutError = FString::Printf(TEXT("%s에 AI 장비가 처리하지 않는 EquippedEffects·PassiveAbilities가 있습니다."),
			*Definition.ItemId.ToString());
		return false;
	}
	return true;
}

#if WITH_EDITOR
EDataValidationResult UPDAIEquipmentPreset::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	// 에셋 저장 시점에는 GameInstance가 없으므로 런타임 카탈로그를 조회하지 않는다.
	for (const int32 Slot : GetSlots())
	{
		const UPDItemDefinition* Definition = GetDefinitionForSlot(Slot);
		if (!Definition) continue;
		FString Error;
		if (!CanUseInSlot(*Definition, Slot, Error))
		{
			Context.AddError(FText::FromString(Error));
			Result = EDataValidationResult::Invalid;
		}
		else if (!Definition->FindTrait<UPDItemEquipmentVisualTrait>())
		{
			Context.AddWarning(FText::FromString(FString::Printf(
				TEXT("%s에 Equipment Visual Trait이 없어 착용 외형이 보이지 않습니다."), *Definition->ItemId.ToString())));
		}
	}
	return Result;
}
#endif
