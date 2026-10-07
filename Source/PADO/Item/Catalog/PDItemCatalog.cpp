#include "PADO/Item/Catalog/PDItemCatalog.h"

#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"

bool UPDItemCatalog::Initialize(const TArray<UPDItemDefinition*>& InDefinitions, FString& OutError)
{
	OutError.Reset();
	if (bInitialized)
	{
		OutError = TEXT("아이템 카탈로그는 한 번만 초기화한다.");
		return false;
	}

	TMap<FGameplayTag, TObjectPtr<UPDItemDefinition>> NewDefinitions;
	for (UPDItemDefinition* Definition : InDefinitions)
	{
		if (!Definition)
		{
			OutError = TEXT("비어 있는 정의가 있습니다.");
			return false;
		}
		if (!Definition->ItemId.IsValid())
		{
			OutError = FString::Printf(TEXT("'%s'에 ItemId가 없습니다."), *GetNameSafe(Definition));
			return false;
		}

		FString DefinitionError;
		if (!Definition->Validate(DefinitionError))
		{
			OutError = FString::Printf(
				TEXT("'%s'가 유효하지 않습니다: %s"),
				*GetNameSafe(Definition),
				*DefinitionError);
			return false;
		}

		if (const TObjectPtr<UPDItemDefinition>* Existing = NewDefinitions.Find(Definition->ItemId))
		{
			OutError = FString::Printf(
				TEXT("ItemId '%s'가 '%s'와 '%s'에 겹칩니다."),
				*Definition->ItemId.ToString(),
				*GetNameSafe(Existing->Get()),
				*GetNameSafe(Definition));
			return false;
		}
		NewDefinitions.Add(Definition->ItemId, Definition);
	}

	Definitions = MoveTemp(NewDefinitions);
	bInitialized = true;
	return true;
}

const UPDItemDefinition* UPDItemCatalog::FindDefinition(FGameplayTag ItemId) const
{
	const TObjectPtr<UPDItemDefinition>* Definition = Definitions.Find(ItemId);
	return Definition ? Definition->Get() : nullptr;
}

bool UPDItemCatalog::ValidateInstance(const FPDItemInstance& Instance, FString& OutError) const
{
	OutError.Reset();
	if (!Instance.InstanceId.IsValid())
	{
		OutError = TEXT("InstanceId가 없습니다.");
		return false;
	}

	const UPDItemDefinition* Definition = FindDefinition(Instance.ItemId);
	if (!Definition)
	{
		OutError = FString::Printf(TEXT("알 수 없는 종류 '%s'입니다."), *Instance.ItemId.ToString());
		return false;
	}

	if (Instance.Quantity < 1 || Instance.Quantity > Definition->MaxStackSize)
	{
		OutError = FString::Printf(
			TEXT("수량 %d이 1~%d 범위를 벗어났습니다."),
			Instance.Quantity,
			Definition->MaxStackSize);
		return false;
	}

	// 장전 탄은 탄창이 있는 무기만 갖는다. 다른 아이템에 값이 있으면 어딘가에서 상태가 섞였다.
	const UPDItemMagazineTrait* Magazine = Definition->FindTrait<UPDItemMagazineTrait>();
	if (!Magazine)
	{
		if (Instance.LoadedAmmo != 0 || Instance.LoadedAmmoItemId.IsValid())
		{
			OutError = TEXT("탄창이 없는 아이템에 장전 탄이 있습니다.");
			return false;
		}
		return true;
	}

	if (Instance.LoadedAmmo < 0 || Instance.LoadedAmmo > Magazine->Capacity)
	{
		OutError = FString::Printf(
			TEXT("장전 탄 %d이 0~%d 범위를 벗어났습니다."),
			Instance.LoadedAmmo,
			Magazine->Capacity);
		return false;
	}
	return true;
}
