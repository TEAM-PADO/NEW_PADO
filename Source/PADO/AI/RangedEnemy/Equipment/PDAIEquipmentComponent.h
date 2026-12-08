// 포함 기능
// - BP 기본값·배치 개체별 장비 프리셋 지정과 서버 전용 프리셋 교체
// - 프리셋 ItemId를 카탈로그로 다시 확정해 5칸 장착 목록 후보를 만들고 TryRestore로 검증
// - 공용 인벤토리의 장착 효과·패시브·탄약·외형 경로 재사용
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ActiveGameplayEffectHandle.h"
#include "PADO/Inventory/PDItemContainer.h"
#include "PADO/Item/Trait/PDItemEquipmentTrait.h"
#include "PDAIEquipmentComponent.generated.h"

class UPDAbilitySystemComponent;
class UPDAIEquipmentPreset;
class UPDItemCatalog;
class UPDInventoryComponent;

/** 장착 갱신 결과. 실패일 때만 프리셋 교체를 되돌린다. */
enum class EPDAIEquipmentApplyResult : uint8
{
	/** 프리셋의 장비·시작 물품을 공용 인벤토리에 반영했거나 이미 적용한 상태다. */
	Applied,
	/** 서버가 아니거나 ASC Avatar가 아직 준비되지 않았거나 이미 죽어서 적용하지 않았다. 사망한 적의 프리셋 변경은 SetEquipmentPreset이 먼저 거부한다. */
	NotReady,
	/** 카탈로그·장착 목록·능력치 적용이 실패해 이전 장착 상태를 유지했다. */
	Failed,
};

/** AI 프리셋을 공용 인벤토리의 시작 장비·물품으로 반영한다. 효과·탄약·외형은 인벤토리 하나가 관리한다. */
UCLASS(ClassGroup=(PD), meta=(BlueprintSpawnableComponent))
class PADO_API UPDAIEquipmentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDAIEquipmentComponent();

	/**
	 * 서버에서 프리셋을 바꾸고 바로 장착 상태를 갱신한다. null이면 프리셋 장비를 벗어 인벤토리에 보관한다.
	 * 적용에 실패하면 이전 프리셋으로 되돌린다. 준비 전이면 새 프리셋을 두고 BeginPlay·PossessedBy에서 적용한다.
	 * 이미 죽은 적이면 프리셋을 바꾸지 않는다.
	 * PIE에서 장착·교체·해제를 시험하는 진입점이기도 하다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="PADO|AI|Equipment")
	void SetEquipmentPreset(UPDAIEquipmentPreset* NewPreset);

	UFUNCTION(BlueprintPure, Category="PADO|AI|Equipment")
	UPDAIEquipmentPreset* GetEquipmentPreset() const { return EquipmentPreset; }

	/**
	 * 서버에서 최초 적용 또는 프리셋 변경 때 장착 상태를 맞춘다. ASC의 Avatar가 준비되지 않았거나 몸이 죽었으면 아무것도 하지 않는다.
	 * 여러 번 불러도 한 번 적용한 결과와 같다. 원거리 적의 BeginPlay·PossessedBy가 Super 뒤에 부른다.
	 */
	EPDAIEquipmentApplyResult RefreshEquipment();

	/**
	 * 서버에서, 소지품을 시체로 옮긴 뒤 부른다. 프리셋의 CorpseWeaponReplacements로 적 전용 무기를 플레이어용으로 바꾸거나 빼고,
	 * CorpseBonusItems를 더 넣는다. 바뀐 물품 수를 돌려준다.
	 */
	int32 ApplyCorpseLoot(class UPDLootContainerComponent& Corpse) const;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** BP 기본값과 레벨에 배치한 개체별로 지정한다. 비우면 장비 없음. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|AI|Equipment")
	TObjectPtr<UPDAIEquipmentPreset> EquipmentPreset;

private:
	bool HasServerAuthority() const;
	EPDAIEquipmentApplyResult ApplyEquipment();
	UFUNCTION()
	void HandleInventoryChanged();
	TWeakObjectPtr<UPDInventoryComponent> BoundInventory;
	bool bApplyingPreset = false;
	bool bSupplyingAmmo = false;
	UPROPERTY(Transient)
	TObjectPtr<UPDAIEquipmentPreset> AppliedPreset;
	bool bPresetApplied = false;
	bool bStartingItemsGranted = false;
};
