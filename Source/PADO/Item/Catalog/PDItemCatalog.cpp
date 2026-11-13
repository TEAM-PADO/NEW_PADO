#include "PADO/Item/Catalog/PDItemCatalog.h"

#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PADO/Item/Trait/PDItemAmmoTrait.h"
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

	// 탄창의 시작 탄종은 목록에 있는 같은 규격의 탄이어야 한다. 정의 하나만 봐서는 알 수 없다.
	for (const TPair<FGameplayTag, TObjectPtr<UPDItemDefinition>>& Pair : NewDefinitions)
	{
		const UPDItemMagazineTrait* Magazine = Pair.Value->FindTrait<UPDItemMagazineTrait>();
		if (!Magazine || !Magazine->UsesInventoryAmmo())
		{
			continue;
		}

		const TObjectPtr<UPDItemDefinition>* Starting = NewDefinitions.Find(Magazine->StartingAmmoItemId);
		const UPDItemAmmoTrait* Ammo = Starting ? (*Starting)->FindTrait<UPDItemAmmoTrait>() : nullptr;
		if (!Ammo || Ammo->Caliber != Magazine->Caliber)
		{
			OutError = FString::Printf(
				TEXT("'%s'의 시작 탄종 '%s'이 같은 규격의 탄이 아닙니다."),
				*GetNameSafe(Pair.Value),
				*Magazine->StartingAmmoItemId.ToString());
			return false;
		}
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

	// 장전 탄종은 이 탄창 규격의 탄이어야 한다. 탄이 들어 있으면 탄종도 알아야 탄종을 바꿀 때
	// 돌려줄 수 있다. 빈 탄창은 마지막 탄종을 기억할 수 있다.
	if (Instance.LoadedAmmoItemId.IsValid())
	{
		if (!IsAmmoFor(Instance.LoadedAmmoItemId, *Magazine))
		{
			OutError = FString::Printf(
				TEXT("장전 탄종 '%s'이 탄창 규격과 맞지 않습니다."),
				*Instance.LoadedAmmoItemId.ToString());
			return false;
		}
	}
	else if (Magazine->UsesInventoryAmmo() && Instance.LoadedAmmo > 0)
	{
		OutError = TEXT("규격이 있는 탄창에 탄이 있으면 탄종도 있어야 합니다.");
		return false;
	}
	return true;
}

bool UPDItemCatalog::IsAmmoFor(FGameplayTag AmmoItemId, const UPDItemMagazineTrait& Magazine) const
{
	const UPDItemDefinition* Definition = FindDefinition(AmmoItemId);
	const UPDItemAmmoTrait* Ammo = Definition ? Definition->FindTrait<UPDItemAmmoTrait>() : nullptr;
	return Ammo && Magazine.UsesInventoryAmmo() && Ammo->Caliber == Magazine.Caliber;
}

TArray<const UPDItemDefinition*> UPDItemCatalog::FindAmmoFor(const UPDItemMagazineTrait& Magazine) const
{
	TArray<const UPDItemDefinition*> Result;
	for (const TPair<FGameplayTag, TObjectPtr<UPDItemDefinition>>& Pair : Definitions)
	{
		if (IsAmmoFor(Pair.Key, Magazine))
		{
			Result.Add(Pair.Value.Get());
		}
	}

	Result.Sort([](const UPDItemDefinition& Left, const UPDItemDefinition& Right)
	{
		const int32 LeftOrder = Left.FindTrait<UPDItemAmmoTrait>()->SelectionOrder;
		const int32 RightOrder = Right.FindTrait<UPDItemAmmoTrait>()->SelectionOrder;
		return LeftOrder != RightOrder
			? LeftOrder < RightOrder
			: Left.ItemId.GetTagName().LexicalLess(Right.ItemId.GetTagName());
	});
	return Result;
}

int32 UPDItemCatalog::FindLootBundleSize(FGameplayTag ItemId) const
{
	const UPDItemDefinition* Definition = FindDefinition(ItemId);
	if (!Definition) return 0;
	if (!Definition->FindTrait<UPDItemAmmoTrait>()) return 1;
	int32 Capacity = MAX_int32;
	for (const auto& Pair : Definitions)
	{
		const auto* Magazine = Pair.Value->FindTrait<UPDItemMagazineTrait>();
		if (Magazine && IsAmmoFor(ItemId, *Magazine)) Capacity = FMath::Min(Capacity, Magazine->Capacity);
	}
	return Capacity == MAX_int32 ? 0 : Capacity;
}
