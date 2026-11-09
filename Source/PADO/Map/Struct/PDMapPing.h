// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "PDMapPing.generated.h"

class APlayerState;

/** 지도 위치 핑입니다(L-06). 플레이어당 하나이고 고정된 월드 위치를 가리킵니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDMapPing
{
	GENERATED_BODY()

	/** 핑을 찍은 플레이어입니다. */
	UPROPERTY(BlueprintReadOnly, Category = "Map")
	TObjectPtr<APlayerState> Owner = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Map")
	FVector_NetQuantize Location = FVector::ZeroVector;

	/** 찍은 레이드입니다. 다른 레이드의 핑은 보이지 않습니다. */
	UPROPERTY(BlueprintReadOnly, Category = "Map")
	FGuid RaidId;

	/** 같은 지점에 다시 찍은 핑도 새 알림으로 식별한다. */
	UPROPERTY()
	uint32 Revision = 0;
};
