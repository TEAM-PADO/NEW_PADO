// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServiceSaveState.generated.h"

/** 결과를 개인 저장에 반영한 상태입니다(L-02 `SaveState`). 저장 실패여도 서버 결과는 이미 확정된 상태입니다. */
UENUM(BlueprintType)
enum class EPDServiceSaveState : uint8
{
	/** 저장할 변경이 없습니다(거절 등). */
	None,
	/** 저장을 요청했고 완료를 기다립니다. */
	Pending,
	/** 파일 저장까지 끝났습니다. */
	Saved,
	/** 저장에 실패했습니다. 재시도 전까지 완료로 표시하지 않습니다. */
	Failed,
	/** 실패한 저장을 다시 시도하는 중입니다. */
	Retrying
};
