// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "NPC/Enum/PDNPCService.h"
#include "NPC/Enum/PDServiceNPCRole.h"
#include "PDNPCData.generated.h"

/**
 * 캠프 NPC 한 명의 데이터다(`DT_NPCs` 한 행). 필드는 `Plan/데이터/NPCs.csv`의 열과 같고, 행 이름이 NPC ID(`NPC_Blacksmith` 등)다.
 * CSV를 고친 뒤 `Scripts/ImportNPCData.py`로 다시 가져온다. NPC를 늘릴 때는 행을 추가하고 `APDServiceNPC`에 그 행을 고른다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDNPCData : public FTableRowBase
{
	GENERATED_BODY()

	/** 코드의 역할이다. 이름표의 역할 이름("대장장이" 등)과 상점 구분에 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	EPDServiceNPCRole Role = EPDServiceNPCRole::Blacksmith;

	/** 표시 이름이다(예: 강 반장). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	FText DisplayName;

	/** 제공하는 서비스다. 순서대로 NPC 창의 탭이 된다(Buy·Sell은 거래 탭 하나). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	TArray<EPDNPCService> Services;

	/** 맡은 의뢰의 행 이름이다(`Plan/데이터/Quests.csv`의 Name). 있으면 의뢰 탭이 붙는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	TArray<FName> Quests;

	/** 기획 메모다. 화면에 쓰지 않는다. */
	UPROPERTY(EditAnywhere, Category = "PADO|NPC")
	FString Notes;
};
