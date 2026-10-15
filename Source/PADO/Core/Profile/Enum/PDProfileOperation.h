#pragma once

#include "CoreMinimal.h"
#include "PDProfileOperation.generated.h"

/** 프로필 UI 요청 종류입니다. 동일 완료 이벤트에서 RequestId와 함께 확인합니다. */
UENUM(BlueprintType)
enum class EPDProfileOperation : uint8
{
	/** 아직 요청이 없습니다. */
	None,
	/** 현재 계정의 세 슬롯을 조회합니다. */
	QuerySlots,
	/** 빈 슬롯에 새 프로필을 만들고 최초 저장합니다. */
	CreateSlot,
	/** 기존 슬롯을 선택하고 비동기로 로드합니다. */
	LoadSlot,
	/** 선택한 한 슬롯의 파일을 삭제합니다. */
	DeleteSlot,
	/** 현재 선택한 프로필을 기존 저장 큐로 저장합니다. */
	SaveProfile
};
