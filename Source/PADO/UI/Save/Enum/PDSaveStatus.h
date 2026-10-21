// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDSaveStatus.generated.h"

/** 화면 구석에 보여 줄 개인 저장 상태다. */
UENUM(BlueprintType)
enum class EPDSaveStatus : uint8
{
	Hidden		UMETA(DisplayName = "Hidden"),
	Saving		UMETA(DisplayName = "Saving"),
	Retrying	UMETA(DisplayName = "Retrying"),
	Failed		UMETA(DisplayName = "Failed"),
	Saved		UMETA(DisplayName = "Saved"),
	/** NPC 거래가 코어에 접수됐지만 파일 저장은 아직 예약되지 않았다. */
	Waiting		UMETA(DisplayName = "Waiting")
};
