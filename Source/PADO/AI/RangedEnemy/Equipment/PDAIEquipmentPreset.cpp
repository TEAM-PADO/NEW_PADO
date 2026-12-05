#include "PDAIEquipmentPreset.h"

#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemAmmoTrait.h"
#include "PADO/Item/Trait/PDItemEquipmentTrait.h"
#include "PADO/Item/Trait/PDItemEquipmentVisualTrait.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

const UPDItemDefinition* UPDAIEquipmentPreset::GetDefinitionForSlot(const int32 Slot) const
{
	switch (Slot)
	{
	case PrimaryWeaponSlot: return PrimaryWeapon;
	case SecondaryWeaponSlot: return SecondaryWeapon;
	case HelmetSlot: return Helmet;
	case VestSlot: return Vest;
	case BackpackSlot: return Backpack;
	default: return nullptr;
	}
}

FGameplayTag UPDAIEquipmentPreset::ResolveStartingLoadedAmmo(const UPDItemMagazineTrait& Magazine, const UPDItemCatalog& Catalog) const
{
	if (StartingLoadedAmmo && Catalog.IsAmmoFor(StartingLoadedAmmo->ItemId, Magazine))
	{
		return StartingLoadedAmmo->ItemId;
	}
	return Magazine.StartingAmmoItemId;
}

TConstArrayView<int32> UPDAIEquipmentPreset::GetSlots()
{
	static constexpr int32 Slots[] = { PrimaryWeaponSlot, SecondaryWeaponSlot, HelmetSlot, VestSlot, BackpackSlot };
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
	if ((Equipment ? Equipment->SlotType : (Definition.IsWeapon() ? EPDEquipmentType::Weapon : EPDEquipmentType::None)) != Expected)
	{
		OutError = FString::Printf(TEXT("%s는 장착칸 %d의 장비 종류가 아닙니다."), *Definition.ItemId.ToString(), Slot);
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
		else if (!UPDInventoryComponent::IsWeaponSlot(Slot) && !Definition->FindTrait<UPDItemEquipmentVisualTrait>())
		{
			Context.AddWarning(FText::FromString(FString::Printf(
				TEXT("%s에 Equipment Visual Trait이 없어 착용 외형이 보이지 않습니다."), *Definition->ItemId.ToString())));
		}
	}
	if (StartingLoadedAmmo)
	{
		// 카탈로그 없이 볼 수 있는 규칙만 검사한다: 탄약이어야 하고, 지정한 무기 중 하나와 규격이 같아야 한다.
		const UPDItemAmmoTrait* Ammo = StartingLoadedAmmo->FindTrait<UPDItemAmmoTrait>();
		bool bFitsWeapon = false;
		for (const UPDItemDefinition* Weapon : { PrimaryWeapon.Get(), SecondaryWeapon.Get() })
		{
			const UPDItemMagazineTrait* Magazine = Weapon ? Weapon->FindTrait<UPDItemMagazineTrait>() : nullptr;
			bFitsWeapon |= Ammo && Magazine && Magazine->UsesInventoryAmmo() && Ammo->Caliber == Magazine->Caliber;
		}
		if (!bFitsWeapon)
		{
			Context.AddError(FText::FromString(FString::Printf(
				TEXT("처음 장전할 탄 %s가 이 프리셋의 무기에 맞는 탄약이 아닙니다."), *GetNameSafe(StartingLoadedAmmo))));
			Result = EDataValidationResult::Invalid;
		}
	}
	return Result;
}
#endif
