#pragma once

#include "CoreMinimal.h"
#include "Character/Struct/PDClothingSelection.h"
#include "Inventory/Struct/PDPersonalItemSnapshot.h"
#include "NPC/Service/Struct/PDServiceProgressData.h"
#include "NPC/Service/Struct/PDServiceCheckpointReceipt.h"
#include "PDProfileCheckpoint.generated.h"

/** 서버가 확정한 개인 저장 결과입니다. 로컬 파일 요청 ID와 별개의 결과 ID를 사용합니다. */
USTRUCT()
struct PADO_API FPDProfileCheckpoint
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionId;
	UPROPERTY()
	FGuid ProfileId;
	UPROPERTY()
	FGuid ResultId;
	UPROPERTY()
	int64 Sequence = 0;
	UPROPERTY()
	FPDPersonalItemSnapshot Items;
	/** 물품과 동일한 서버 확정 사본으로 전달할 NPC 진행과 마지막 능력 선택입니다. */
	UPROPERTY()
	FPDServiceProgressData NPCProgress;
	/** 이 승인된 사본에 포함된 최근 NPC 결과입니다. 접수만으로 파일 저장 성공을 의미하지 않습니다. */
	UPROPERTY()
	TArray<FPDServiceCheckpointReceipt> NPCReceipts;
	UPROPERTY()
	FName LastSelectedAbility;
	UPROPERTY()
	FPDClothingSelection Clothing;

	/** 이 결과와 함께 영구 저장할 현재 미완료 출격입니다. 일반 저장에서도 기록을 보존합니다. */
	UPROPERTY()
	FGuid ActiveRaidId;

	/** 서버가 결과 또는 시작 전 취소를 확정한 출격입니다. 물품과 같은 저장 사본에 담습니다. */
	UPROPERTY()
	FGuid ResolvedRaidId;
};
