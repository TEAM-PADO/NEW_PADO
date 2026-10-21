#pragma once

#include "CoreMinimal.h"
#include "PDRegionAccessCode.generated.h"

/** UI가 오류 문자열을 비교하지 않고 지역 선택·출격 거절을 구분하는 코드입니다. */
UENUM(BlueprintType)
enum class EPDRegionAccessCode : uint8
{
	/** 현재 참가자 전원이 해당 지역에 입장할 수 있습니다. */
	Allowed,
	/** 등록되지 않은 지역 ID입니다. */
	UnknownRegion,
	/** 중복 ID·기본 지역 누락·잘못된 맵 등 지역 설정에 오류가 있습니다. */
	InvalidConfiguration,
	/** 해금 여부와 무관하게 아직 플레이할 수 없는 지역입니다. */
	Unavailable,
	/** 현재 참가자의 개인 프로필 또는 NPC 진행 복원이 끝나지 않았습니다. */
	ProfileNotReady,
	/** 한 명 이상이 해당 지역을 해금하지 않았습니다. */
	Locked,
	/** 지역 선택을 요청한 사람이 서버가 식별한 방장이 아닙니다. */
	NotHost,
	/** 정거장이 아니거나 출격·종료·나가기가 진행 중인 요청입니다. */
	InvalidState
};
