// 포함 기능
// - 원거리 적이 착용할 헬멧·조끼·배낭의 기존 아이템 정의 참조(빈 슬롯 허용)
// - 장착칸 번호와 슬롯별 기대 장비 종류
// - 에셋 저장 검증: 장비 종류 일치, 아이템 ID, 필요한 Trait, AI 경로가 처리하지 않는 효과 금지
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PDAIEquipmentPreset.generated.h"

class UPDItemDefinition;

/**
 * 원거리 적 장비 프리셋. 방어 수치는 저장하지 않고 아이템 정의만 가리킨다.
 * 실제 능력치와 외형은 서버가 같은 ItemId로 카탈로그에서 다시 찾은 정의를 기준으로 적용한다.
 */
UCLASS(BlueprintType)
class PADO_API UPDAIEquipmentPreset : public UDataAsset
{
	GENERATED_BODY()

public:
	/** 플레이어 장착칸과 같은 번호다. 헬멧 2, 조끼 3, 배낭 4. */
	static constexpr int32 HelmetSlot = 2;
	static constexpr int32 VestSlot = 3;
	static constexpr int32 BackpackSlot = 4;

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
