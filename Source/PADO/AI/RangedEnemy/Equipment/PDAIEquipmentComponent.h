// 포함 기능
// - BP 기본값·배치 개체별 장비 프리셋 지정과 서버 전용 프리셋 교체
// - 프리셋 ItemId를 카탈로그로 다시 확정해 5칸 장착 목록 후보를 만들고 TryRestore로 검증
// - 같은 장착 목록으로 UPDGE_EquipmentStats 방어 효과와 기존 장비 외형을 함께 갱신(중복 적용 없음)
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

/** 장착 갱신 결과. 실패일 때만 프리셋 교체를 되돌린다. */
enum class EPDAIEquipmentApplyResult : uint8
{
	/** 현재 프리셋으로 장착을 맞췄다. 카탈로그에 없어 일부 슬롯을 뺀 경우도 포함한다. */
	Applied,
	/** 서버가 아니거나 ASC Avatar가 아직 준비되지 않았거나 이미 죽어서 적용하지 않았다. 사망한 적의 프리셋 변경은 SetEquipmentPreset이 먼저 거부한다. */
	NotReady,
	/** 카탈로그·장착 목록·능력치 적용이 실패해 이전 장착 상태를 유지했다. */
	Failed,
};

/**
 * 원거리 적이 착용한 장비를 서버에서 관리한다. 플레이어 인벤토리의 창고·퀵슬롯·장비 명령은 쓰지 않는다.
 * 능력치는 장착 아이템 정의의 StatModifiers만 적용하고, 외형은 기존 장비 외형 컴포넌트의 복제를 그대로 쓴다.
 * 시체가 된 뒤의 외형 유지는 이번 범위에 포함하지 않는다.
 */
UCLASS(ClassGroup=(PD), meta=(BlueprintSpawnableComponent))
class PADO_API UPDAIEquipmentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDAIEquipmentComponent();

	/**
	 * 서버에서 프리셋을 바꾸고 바로 장착 상태를 갱신한다. null이면 모두 벗는다.
	 * 적용에 실패하면 이전 프리셋으로 되돌린다. 준비 전이면 새 프리셋을 두고 BeginPlay·PossessedBy에서 적용한다.
	 * 이미 죽은 적이면 프리셋을 바꾸지 않는다.
	 * PIE에서 장착·교체·해제를 시험하는 진입점이기도 하다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="PADO|AI|Equipment")
	void SetEquipmentPreset(UPDAIEquipmentPreset* NewPreset);

	UFUNCTION(BlueprintPure, Category="PADO|AI|Equipment")
	UPDAIEquipmentPreset* GetEquipmentPreset() const { return EquipmentPreset; }

	/**
	 * 서버에서 현재 프리셋으로 장착 상태를 맞춘다. ASC의 Avatar가 준비되지 않았거나 몸이 죽었으면 아무것도 하지 않는다.
	 * 여러 번 불러도 한 번 적용한 결과와 같다. 원거리 적의 BeginPlay·PossessedBy가 Super 뒤에 부른다.
	 */
	EPDAIEquipmentApplyResult RefreshEquipment();

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** BP 기본값과 레벨에 배치한 개체별로 지정한다. 비우면 장비 없음. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|AI|Equipment")
	TObjectPtr<UPDAIEquipmentPreset> EquipmentPreset;

private:
	bool HasServerAuthority() const;
	/** 프리셋 슬롯을 카탈로그로 확정해 장착 목록 항목을 만든다. 쓸 수 없는 슬롯은 제외하고 Error 로그를 남긴다. */
	void BuildEntries(const UPDItemCatalog& Catalog, TArray<FPDItemContainerEntry>& OutEntries) const;
	/** 장착 목록의 StatModifiers를 합쳐 UPDGE_EquipmentStats 하나로 반영한다. 실패하면 false. */
	bool ApplyStats(UPDAbilitySystemComponent& ASC, const FPDItemContainer& Equipment, const UPDItemCatalog& Catalog);
	void ClearStats();

	/** 서버가 마지막으로 성공 반영한 장착 목록. 효과와 외형이 같은 목록을 쓴다. */
	FPDItemContainer EquippedItems;

	TWeakObjectPtr<UPDAbilitySystemComponent> StatAbilitySystem;
	FActiveGameplayEffectHandle StatHandle;
	TArray<FPDEquipmentStatModifier> AppliedStats;
};
