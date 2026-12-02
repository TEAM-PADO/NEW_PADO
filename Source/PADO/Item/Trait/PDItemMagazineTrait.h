#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PDItemMagazineTrait.generated.h"

class UAnimMontage;
class UAnimSequenceBase;

/**
 * 탄창을 쓰는 아이템에 추가한다.
 *
 * Trait이 있으면 탄창 기능이 켜진 것이다. 별도의 사용 여부 플래그를 두지
 * 않는다. 현재 탄약과 재장전 상태는 `UPDWeaponMagazineComponent`가 소유한다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "Magazine"))
class PADO_API UPDItemMagazineTrait : public UPDItemTrait
{
	GENERATED_BODY()

public:
	virtual bool Validate(FString& OutError) const override;

	/** 무기마다 장전된 탄 수와 탄종이 다르다. 쌓으면 그 상태가 섞인다. */
	virtual bool RequiresSingleInstance() const override { return true; }

	/** 탄창 하나에 들어가는 탄약 수. */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Settings",
		meta = (ClampMin = "1"))
	int32 Capacity = 30;

	/**
	 * 이 탄창에 넣는 탄의 규격이다. 같은 규격의 탄(Ammo Trait)을 인벤토리에서 꺼내 장전한다.
	 * 비우면 인벤토리 탄을 쓰지 않고 재장전마다 가득 찬다(시험용 무기 등).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Ammo", meta = (Categories = "Item.Caliber"))
	FGameplayTag Caliber;

	/**
	 * 처음부터 가득 찬 탄창(레벨 배치 등)과 인벤토리 없이 채우는 탄창에 들어 있는 탄종이다.
	 * 규격이 있으면 지정해야 하고, 같은 규격의 탄이어야 한다(카탈로그가 확인한다).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Ammo", meta = (Categories = "Item.Id"))
	FGameplayTag StartingAmmoItemId;

	/** 인벤토리의 탄을 꺼내 장전하는 탄창인가. */
	bool UsesInventoryAmmo() const { return Caliber.IsValid(); }

	/**
	 * 재장전 몽타주다. 충전 시점은 몽타주에 찍은 Reload Complete 노티파이가
	 * 정하므로 재장전 시간을 따로 적지 않는다.
	 *
	 * 비워 두면 몽타주 없이 즉시 충전한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings")
	TObjectPtr<UAnimMontage> ReloadMontage;

	/** 재장전 몽타주 재생 속도다. 높을수록 빨리 장전한다. */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Settings",
		meta = (ClampMin = "0.01", UIMin = "0.1", UIMax = "3.0"))
	float ReloadSpeed = 1.0f;

	/**
	 * 재장전 동안 총 메시(아이템 메시)에 재생하는 총 자체 동작이다(탄창 멈치·노리쇠 등).
	 * 총 메시 골격으로 만든 동작이어야 한다. 비우면 총은 움직이지 않는다(정조준 §12 1-B).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Item Animation")
	TObjectPtr<UAnimSequenceBase> ReloadItemAnimation;

	/**
	 * 빈 탄창에서 재장전할 때 총 메시 동작이다(노리쇠·슬라이드를 당김, 정조준 §20 C). 비우면 Reload Item Animation을 쓴다.
	 * 길이 맞추기는 Reload Item Animation과 같다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Item Animation")
	TObjectPtr<UAnimSequenceBase> ReloadItemAnimationEmpty;

	/**
	 * 켜면 총 동작 길이를 실제 재장전 시간(몽타주 길이·속도·연구 반영)에 맞춰 늘이거나 줄인다.
	 * 끄면 몽타주와 같은 재생 속도로 재생한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Item Animation")
	bool bFitReloadItemAnimationToReload = true;

	/**
	 * 몽타주에서 충전이 일어나는 시각이다. 노티파이가 없으면 몽타주 전체
	 * 길이를 돌려준다. 몽타주가 없으면 0이다.
	 */
	float GetReloadCompleteTime() const;
};
