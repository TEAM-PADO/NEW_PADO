#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "PADO/Item/Struct/PDItemPresentationStruct.h"
#include "PADO/Item/Trait/PDItemEquipmentTrait.h"
#include "PDItemDefinition.generated.h"

class UTexture2D;
class UPDAbilityDefinition;
class UPDItemTrait;

/** 모든 월드 아이템의 불변 구성 데이터다. 기능은 선택 설정과 Action으로 조립한다. */
UCLASS(BlueprintType)
class PADO_API UPDItemDefinition : public UPrimaryDataAsset, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	/** 분류 태그(ItemTags)를 내놓는다. */
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(
		FDataValidationContext& Context) const override;
#endif

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		AssetRegistrySearchable,
		Category = "Item",
		meta = (Categories = "Item.Id"))
	FGameplayTag ItemId;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item")
	TObjectPtr<UTexture2D> Icon;

	/**
	 * 이 아이템의 분류다(Item.Category.*). 분류끼리 묶지 않고 해당하는 것을 모두 단다(예: 회복품이면 Heal,
	 * 총이면 Gun). 사용자 값 규칙처럼 분류로 나누는 기능은 이것만 본다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item", meta = (Categories = "Item.Category"))
	FGameplayTagContainer ItemTags;

	/**
	 * 한 슬롯에 쌓을 수 있는 최대 수량이다. 1이면 쌓지 않는다.
	 * 개체마다 상태가 다른 아이템(탄창이 있는 무기 등)은 1이어야 한다.
	 */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Item|Inventory",
		meta = (ClampMin = "1"))
	int32 MaxStackSize = 1;

	/** 한 개의 무게다. 무기는 장전된 탄을 포함한 고정 무게라 장전 탄 수에 따라 바뀌지 않는다. */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Item|Inventory",
		meta = (ClampMin = "0.0", Units = "kg"))
	float Weight = 0.0f;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Item",
		meta = (ShowOnlyInnerProperties))
	FPDItemPresentationStruct Presentation;

	/** 비어 있으면 사용 Ability가 없는 운반 전용 아이템이다. */
	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category = "Item|Action")
	TObjectPtr<UPDAbilityDefinition> UseAction;

	/**
	 * 이 아이템이 갖는 선택 기능이다. 필요한 것만 추가한다.
	 *
	 * 넣지 않은 기능은 값 자체가 존재하지 않는다. 새 기능을 만들 때 이 클래스에
	 * 필드를 늘리지 말고 `UPDItemTrait` 파생 클래스를 추가한다.
	 * 같은 클래스를 두 개 넣으면 하나가 조용히 무시되므로 Validate가 막는다.
	 */
	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category = "Item|Traits")
	TArray<TObjectPtr<UPDItemTrait>> Traits;

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	bool IsUsable() const;

	/**
	 * 무기인지다. ItemId가 Item.Id.Weapon 아래면 무기다.
	 * 무기는 주우면 손(4단계부터 빈 장착칸)으로 가고, 그 밖의 아이템은 인벤토리로 간다.
	 */
	UFUNCTION(BlueprintPure, Category = "PD|Item")
	bool IsWeapon() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	EPDEquipmentType GetEquipmentType() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	bool IsEquippable() const { return GetEquipmentType() != EPDEquipmentType::None; }

	/**
	 * 퀵슬롯(3~6번)에 등록할 수 있는지다. Quickslot Trait이 있으면 등록할 수 있다.
	 * 등록은 종류를 가리키기만 하고 아이템은 인벤토리에 그대로 있다.
	 */
	UFUNCTION(BlueprintPure, Category = "PD|Item")
	bool CanRegisterQuickslot() const;

	/** 같은 종류끼리 한 슬롯에 쌓을 수 있는지다. */
	UFUNCTION(BlueprintPure, Category = "PD|Item")
	bool SupportsStacking() const;

	/** 개체마다 다른 상태를 갖는 Trait이 있는지다. 있으면 쌓을 수 없다. */
	bool RequiresSingleInstance() const;

	/** 없으면 nullptr을 반환한다. 매 프레임 부르지 말고 호출부에서 캐시한다. */
	UFUNCTION(BlueprintPure, Category = "PD|Item", meta = (DeterminesOutputType = "TraitClass"))
	const UPDItemTrait* FindTrait(TSubclassOf<UPDItemTrait> TraitClass) const;

	template <typename TraitType>
	const TraitType* FindTrait() const
	{
		return Cast<TraitType>(FindTrait(TraitType::StaticClass()));
	}

	virtual bool Validate(FString& OutError) const;

	/** Asset Manager 설정(`DefaultGame.ini`)의 Primary Asset Type과 같은 값이다. */
	static const FPrimaryAssetType PrimaryAssetType;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(PrimaryAssetType, GetFName());
	}
};
