// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServiceFileSaveState.generated.h"

/** 코어가 알려 주는 파일 저장 상태입니다. 세션 반영(접수)과는 별개입니다. */
UENUM(BlueprintType)
enum class EPDServiceFileSaveState : uint8
{
	/** 파일 저장이 아직 예약되지 않았습니다. 저장 시도 번호는 0입니다. */
	NotScheduled,
	/** 파일 저장을 예약했거나 쓰는 중입니다. */
	Pending,
	/** 파일 저장을 마쳤습니다. */
	Saved,
	/** 파일 저장에 실패했습니다. 재시도는 새 저장 시도 번호의 Pending으로 시작합니다. */
	Failed
};
