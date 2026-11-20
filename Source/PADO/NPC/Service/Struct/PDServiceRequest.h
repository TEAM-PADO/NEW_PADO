// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "NPC/Service/Enum/PDServiceType.h"
#include "NPC/Service/Struct/PDServiceSlot.h"
#include "PDServiceRequest.generated.h"

/**
 * NPC 서비스 요청입니다(L-01). 화면은 의도만 보내고, 서버가 준비 상태·소유·해금·재화·재료·공간을 다시 검사합니다.
 * 같은 RequestId가 다시 와도 서버는 한 번만 처리하고 처음 결과를 돌려줍니다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDServiceRequest
{
	GENERATED_BODY()

	/** 플레이어마다 1부터 늘어나는 요청 번호입니다. 0은 아직 보내지 않은 요청입니다. 다시 시도할 때도 같은 번호를 씁니다. */
	UPROPERTY(BlueprintReadOnly)
	int64 RequestId = 0;

	/** 요청할 때 화면이 그리던 개인 진행 개정 번호(L-03)입니다. 서버 값보다 오래되면 StaleRevision으로 거절합니다. */
	UPROPERTY(BlueprintReadOnly)
	int64 ViewRevision = 0;

	UPROPERTY(BlueprintReadOnly)
	EPDServiceType Service = EPDServiceType::None;

	/** 서비스를 연 NPC의 데이터 행(`NPCs.csv`의 Name, 예: NPC_Supplier)입니다. */
	UPROPERTY(BlueprintReadOnly)
	FName NpcId;

	/** 아이템 서비스의 대상 Item.Id.* 태그입니다. 의뢰·연구는 DefinitionId를 사용합니다. */
	UPROPERTY(BlueprintReadOnly)
	FGameplayTag TargetId;

	/** Quest/research CSV row ID. Item services continue to use TargetId. */
	UPROPERTY(BlueprintReadOnly)
	FName DefinitionId;

	/** 구매·판매·제작 횟수입니다. 수락·제출·연구는 1입니다. */
	UPROPERTY(BlueprintReadOnly)
	int32 Quantity = 1;

	/** 판매할 칸입니다. 판매가 아니면 비웁니다. */
	UPROPERTY(BlueprintReadOnly)
	TArray<FPDServiceSlot> SourceSlots;

	/** A single-stack sale from the station inventory, without opening an NPC screen. */
	UPROPERTY(BlueprintReadOnly)
	bool bInventorySale = false;
};
