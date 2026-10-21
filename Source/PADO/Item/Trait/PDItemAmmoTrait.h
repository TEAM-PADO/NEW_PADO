#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PDItemAmmoTrait.generated.h"

/**
 * 탄약 아이템에 추가한다.
 *
 * 같은 규격(Caliber)의 탄창에 넣을 수 있다. 한 규격 안의 여러 탄종(기본탄·고급탄 등)은
 * 아이템 종류로 구분하며, 장전된 탄종의 DamageMultiplier를 무기의 기본 피해에 곱한다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "Ammo"))
class PADO_API UPDItemAmmoTrait : public UPDItemTrait
{
	GENERATED_BODY()

public:
	virtual bool Validate(FString& OutError) const override;

	/** 이 탄이 들어가는 규격이다. Magazine Trait의 Caliber가 같은 무기에 넣는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings", meta = (Categories = "Item.Caliber"))
	FGameplayTag Caliber;

	/** 무기 Action의 Data.Damage에 곱한다. 기본탄 1배, 고급탄 2배가 시험값이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings", meta = (ClampMin = "0.01"))
	float DamageMultiplier = 1.0f;

	/** 관통력이다. 맞은 부위의 방어 등급에서 빼고, 남은 차이만큼 피해를 절반씩 줄인다. 일반탄 0이 시험값이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings", meta = (ClampMin = "0"))
	int32 Penetration = 0;

	/**
	 * 한 번도 장전하지 않은 무기를 R로 장전할 때 가진 탄종 중 고르는 순서다.
	 * 작을수록 먼저 고른다(기본탄 0). 탄종 교체 목록도 이 순서로 보인다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings")
	int32 SelectionOrder = 0;
};
