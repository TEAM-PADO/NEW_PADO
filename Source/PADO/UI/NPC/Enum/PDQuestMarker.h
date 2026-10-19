// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDQuestMarker.generated.h"

/** NPC 이름표 옆에 띄우는 의뢰 표시입니다(UI 문서 §3, PM 현재안). 제출 가능이 수락 가능보다 우선입니다. */
UENUM(BlueprintType)
enum class EPDQuestMarker : uint8
{
	None,
	/** 수락할 수 있는 의뢰가 있음 "!" */
	Available,
	/** 재료가 모여 제출할 수 있는 의뢰가 있음 "?" */
	Ready
};
