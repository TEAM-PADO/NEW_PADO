#pragma once

#include "CoreMinimal.h"
#include "Character/Struct/PDClothingSelection.h"
#include "Inventory/Struct/PDPersonalItemSnapshot.h"
#include "NPC/Service/Struct/PDServiceProgressData.h"
#include "PDProfileData.generated.h"

/** 개인 영구 데이터의 값 사본입니다. 전투 및 준비 같은 일시적인 상태는 포함하지 않습니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDProfileData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	FGuid ProfileId;

	UPROPERTY(BlueprintReadOnly)
	int64 ProfileRevision = 0;

	/** 신규 프로필의 빈 스냅샷을 시작 인벤토리에 잘못 적용하지 않도록 구분합니다. */
	UPROPERTY(BlueprintReadOnly)
	bool bHasItemSnapshot = false;

	UPROPERTY(BlueprintReadOnly)
	FPDPersonalItemSnapshot Items;

	/** 물품과 같은 확정 결과에 포함하는 NPC 진행입니다. 보상 실행용 명령이 아닙니다. */
	UPROPERTY(BlueprintReadOnly)
	FPDServiceProgressData NPCProgress;

	/** 마지막 능력 정의 ID입니다. None은 아직 선택하지 않은 상태이며 실제 선택 검증은 능력 연결에서 수행합니다. */
	UPROPERTY(BlueprintReadOnly)
	FName LastSelectedAbility;

	/** Read previous saves that stored one ID for both garments. */
	UPROPERTY()
	FName ClothingPreset;

	UPROPERTY(BlueprintReadOnly)
	FPDClothingSelection Clothing;

	FPDClothingSelection GetClothingSelection() const
	{
		if (Clothing == FPDClothingSelection{} && !ClothingPreset.IsNone())
		{
			FPDClothingSelection Legacy;
			Legacy.Upper = Legacy.Lower = ClothingPreset;
			return Legacy;
		}
		return Clothing;
	}

	/** 파일·서버 제출·체크포인트가 공유하는 형식과 전송 한도 검사입니다. NPC 정의별 조건은 NPC 복원에서 검사합니다. */
	static bool ValidatePersistentProgress(const FPDServiceProgressData& Progress, FName AbilityId, FString& OutError);

	/** 결과가 디스크에 확정되지 않은 출격입니다. 유효한 기록을 로드하면 휴대품 손실을 적용합니다. */
	UPROPERTY(BlueprintReadOnly)
	FGuid ActiveRaidId;

	/** 마지막으로 탈출·실패·시작 전 취소 결과를 반영한 출격입니다. 늦은 결과와 구분합니다. */
	UPROPERTY(BlueprintReadOnly)
	FGuid ResolvedRaidId;
};
