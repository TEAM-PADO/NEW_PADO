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
	 * 한 발씩 장전(샷건, 정조준 §24 B)이다. 켜면 Reload Montage 대신 시작 → 한 발(반복) → 끝 동작을 쓰고,
	 * 한 발 시간이 지날 때마다 1발씩 넣는다. 장전 중 사격하면 넣은 탄은 둔 채 멈춘다.
	 * 다른 탄종으로 바꾸며 장전할 때(탄창에 다른 탄이 남아 있을 때)는 Reload Montage로 한 번에 갈아 끼운다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Per Round Reload")
	bool bReloadPerRound = false;

	/** 몸 동작을 재생할 슬롯이다(상체). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Per Round Reload")
	FName ReloadSlotName = TEXT("TPSUpperBody");

	/** 시작 몸 동작과 시간(초)이다. 동작은 이 시간에 맞춰 늘이거나 줄여 재생한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Per Round Reload")
	TObjectPtr<UAnimSequenceBase> PerRoundStartAnimation;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Per Round Reload", meta = (ClampMin = "0.05", Units = "s"))
	float PerRoundStartSeconds = 0.4f;

	/** 한 발 넣는 몸 동작과 시간(초)이다. 이 시간이 끝날 때 1발이 들어간다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Per Round Reload")
	TObjectPtr<UAnimSequenceBase> PerRoundLoopAnimation;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Per Round Reload", meta = (ClampMin = "0.05", Units = "s"))
	float PerRoundLoopSeconds = 0.45f;

	/** 다 넣은 뒤 끝 몸 동작(펌프 등)과 시간(초)이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Per Round Reload")
	TObjectPtr<UAnimSequenceBase> PerRoundEndAnimation;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Per Round Reload", meta = (ClampMin = "0.05", Units = "s"))
	float PerRoundEndSeconds = 0.5f;

	/** 한 발·끝 구간에 총 메시에서 재생할 동작이다(총 스켈레톤용, 비우면 없음). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Per Round Reload")
	TObjectPtr<UAnimSequenceBase> PerRoundLoopItemAnimation;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Per Round Reload")
	TObjectPtr<UAnimSequenceBase> PerRoundEndItemAnimation;

	/**
	 * 빈 탄창 장전 뒤 마무리(저격총 노리쇠, 정조준 §24 C)다. 탄은 앞의 장전이 끝날 때 차고,
	 * 이 시간 동안은 장전 중으로 남아 쏠 수 없다. 몸 동작은 상체 슬롯(ReloadSlotName)으로 재생한다. 비우면 마무리 없음.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Empty Reload Finish")
	TObjectPtr<UAnimSequenceBase> EmptyFinishAnimation;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Empty Reload Finish", meta = (ClampMin = "0.05", Units = "s"))
	float EmptyFinishSeconds = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings|Empty Reload Finish")
	TObjectPtr<UAnimSequenceBase> EmptyFinishItemAnimation;

	/**
	 * 몽타주에서 충전이 일어나는 시각이다. 노티파이가 없으면 몽타주 전체
	 * 길이를 돌려준다. 몽타주가 없으면 0이다.
	 */
	float GetReloadCompleteTime() const;
};
