#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Misc/Guid.h"
#include "PDItemInstance.generated.h"

/**
 * 인벤토리·장착칸·바닥에 놓인 아이템 한 스택의 값이다.
 *
 * 종류가 공유하는 설정은 `UPDItemDefinition`에 있고, 여기에는 개체마다 다른 값만 둔다.
 * 아이템이 어디로 옮겨지든 이 값이 함께 다니므로, 무기는 장착칸·인벤토리·바닥 어디에
 * 있어도 장전된 탄 수와 탄종을 그대로 가진다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDItemInstance
{
	GENERATED_BODY()

	/** 스택 하나의 영속 ID다. 새로 만들거나 나눌 때만 발급하고, 옮기거나 합칠 때는 그대로 둔다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Item")
	FGuid InstanceId;

	/** 종류다. `UPDItemDefinition::ItemId`와 같은 값이다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Item")
	FGameplayTag ItemId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Item")
	int32 Quantity = 0;

	/** 장전된 탄 수다. 탄창이 있는 무기만 쓰고, 나머지 아이템은 0이다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Item")
	int32 LoadedAmmo = 0;

	/** 장전된 탄종이다. 탄창이 있는 무기만 쓰고, 탄종을 구분하기 전에는 비어 있다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Item")
	FGameplayTag LoadedAmmoItemId;

	/** 새 ID를 발급한 새 스택이다. 서버에서 아이템을 만들 때만 쓴다. */
	static FPDItemInstance MakeNew(FGameplayTag InItemId, int32 InQuantity)
	{
		FPDItemInstance Instance;
		Instance.InstanceId = FGuid::NewGuid();
		Instance.ItemId = InItemId;
		Instance.Quantity = InQuantity;
		return Instance;
	}

	/** 빈 값이 아닌지다. 정의와 맞는지는 `UPDItemCatalog::ValidateInstance`가 본다. */
	bool IsSet() const
	{
		return InstanceId.IsValid() && ItemId.IsValid() && Quantity > 0;
	}

	bool operator==(const FPDItemInstance& Other) const
	{
		return InstanceId == Other.InstanceId &&
			ItemId == Other.ItemId &&
			Quantity == Other.Quantity &&
			LoadedAmmo == Other.LoadedAmmo &&
			LoadedAmmoItemId == Other.LoadedAmmoItemId;
	}

	bool operator!=(const FPDItemInstance& Other) const
	{
		return !(*this == Other);
	}
};
