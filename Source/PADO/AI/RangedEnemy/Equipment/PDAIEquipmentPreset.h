// 포함 기능
// - 원거리 적이 착용할 헬멧·조끼·배낭의 기존 아이템 정의 참조(빈 슬롯 허용)
// - 장착칸 번호와 슬롯별 기대 장비 종류
// - 에셋 저장 검증: 장비 종류 일치, 아이템 ID, 필요한 Trait. 장착 효과·패시브는 공용 인벤토리가 처리
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "PDAIEquipmentPreset.generated.h"

class UPDItemDefinition;
class UPDAIAmmoSupplyPolicy;
class UPDItemCatalog;
class UPDItemMagazineTrait;

/** 스폰 시 인벤토리에 한 번 지급할 탄약·소모품이다. 장착 장비는 아래 전용 슬롯에 지정한다. */
USTRUCT(BlueprintType)
struct FPDAIStartingItem
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|AI|Inventory")
	TObjectPtr<UPDItemDefinition> Definition;
	/** 개수(개). 같은 아이템의 스택 한도를 넘는 수량도 빈 칸에 나누어 지급한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|AI|Inventory", meta = (ClampMin = "1"))
	int32 Quantity = 1;
	/** 퀵슬롯 번호(0~3). -1이면 등록하지 않는다. 지급 시 한 번 반영한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|AI|Inventory", meta = (ClampMin = "-1", ClampMax = "3"))
	int32 Quickslot = INDEX_NONE;
};

/**
 * 원거리 적 장비 프리셋. 방어 수치는 저장하지 않고 아이템 정의만 가리킨다.
 * 실제 능력치와 외형은 서버가 같은 ItemId로 카탈로그에서 다시 찾은 정의를 기준으로 적용한다.
 */
UCLASS(BlueprintType)
class PADO_API UPDAIEquipmentPreset : public UDataAsset
{
	GENERATED_BODY()

public:
	static constexpr int32 PrimaryWeaponSlot = 0;
	static constexpr int32 SecondaryWeaponSlot = 1;
	/** 플레이어 장착칸과 같은 번호다. 헬멧 2, 조끼 3, 배낭 4. */
	static constexpr int32 HelmetSlot = 2;
	static constexpr int32 VestSlot = 3;
	static constexpr int32 BackpackSlot = 4;

	/** 첫 번째 무기. 새로 지급할 때는 해당 무기의 탄창 용량과 시작 탄종으로 장전한다. 예비 탄약은 별도 지급한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|AI|Equipment")
	TObjectPtr<UPDItemDefinition> PrimaryWeapon;
	/** 두 번째 무기. 새로 지급할 때 장전하며, 서버의 Select Equipment Slot으로 교체한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|AI|Equipment")
	TObjectPtr<UPDItemDefinition> SecondaryWeapon;

	/**
	 * 새로 지급하는 무기를 처음 장전할 탄. 비우면 무기의 시작 탄종(보통 일반탄)이다.
	 * 이 탄을 쓸 수 있는 무기에만 적용한다. 재장전은 장전된 탄종만 다시 채우므로 예비탄도 같은 탄을 StartingItems에 넣는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|AI|Equipment")
	TObjectPtr<UPDItemDefinition> StartingLoadedAmmo;

	/** 새로 지급하는 무기를 장전할 탄종이다. StartingLoadedAmmo가 이 탄창에 맞지 않으면 탄창의 시작 탄종이다. */
	FGameplayTag ResolveStartingLoadedAmmo(const UPDItemMagazineTrait& Magazine, const UPDItemCatalog& Catalog) const;

	/** 스폰 후 최초 프리셋 적용 때 한 번 지급한다. 이후 추가 탄약 보급은 선택적인 AmmoSupplyPolicy가 담당한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|AI|Inventory")
	TArray<FPDAIStartingItem> StartingItems;

	/**
	 * 선택적 탄약 보급 정책. 넣으면 StartingItems의 탄약 Quantity(발)를 목표 예비탄 수량으로 유지한다.
	 * 비우면 지급한 탄약만 소비한다. 프리셋을 적용한 서버 AI에 반영되며 사망·시체 상태에서는 보급하지 않는다.
	 */
	UPROPERTY(EditAnywhere, Instanced, BlueprintReadOnly, Category="PADO|AI|Inventory")
	TObjectPtr<UPDAIAmmoSupplyPolicy> AmmoSupplyPolicy;

	/**
	 * 시체에 남길 때 바꿔 넣을 무기다. 키는 적 전용 무기(플레이어용 손 자세·조준 데이터가 없는 것), 값은 대신 남길 플레이어용 무기다.
	 * 값을 비우면 그 무기는 시체에 남기지 않는다. 예: 사냥꾼 스나이퍼 → 플레이어 스나이퍼, 사냥꾼 샷건 → 남기지 않음.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|AI|Corpse")
	TMap<TObjectPtr<UPDItemDefinition>, TObjectPtr<UPDItemDefinition>> CorpseWeaponReplacements;

	/** 죽었을 때 시체에 더 넣는 물품이다(예: 바꿔 넣은 무기의 탄). 퀵슬롯 번호는 쓰지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|AI|Corpse")
	TArray<FPDAIStartingItem> CorpseBonusItems;

	/** 비우면 헬멧을 쓰지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|AI|Equipment")
	TObjectPtr<UPDItemDefinition> Helmet;

	/** 비우면 조끼를 입지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|AI|Equipment")
	TObjectPtr<UPDItemDefinition> Vest;

	/** 비우면 배낭을 메지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|AI|Equipment")
	TObjectPtr<UPDItemDefinition> Backpack;

	/** 지정한 슬롯의 아이템 정의다. 비었으면 null이다. */
	const UPDItemDefinition* GetDefinitionForSlot(int32 Slot) const;

	/** 프리셋이 다루는 장착칸 목록이다. */
	static TConstArrayView<int32> GetSlots();

	/**
	 * 정의가 이 슬롯에 AI 장착 경로로 쓸 수 있는지 검사한다. 저장 검증과 서버 적용이 같은 규칙을 쓴다.
	 * 카탈로그 등록 여부는 보지 않는다(서버가 따로 확인한다).
	 */
	static bool CanUseInSlot(const UPDItemDefinition& Definition, int32 Slot, FString& OutError);

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
