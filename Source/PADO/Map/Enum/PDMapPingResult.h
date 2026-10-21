// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "PDMapPingResult.generated.h"

/** 서버의 핑 요청 판정입니다. */
UENUM()
enum class EPDMapPingResult : uint8
{
	Success,
	/** 진행 중인 레이드가 아닙니다(캠프·로딩·종료 후). */
	NotInRaid,
	/** 레이드 참가자가 아니거나 이미 나가기·탈출했습니다. 사망·관전 중에는 찍을 수 있습니다. */
	NotParticipant,
	/** 이 맵의 지도가 없습니다. */
	NoMap,
	/** 지도 이미지 밖이거나 잘못된 좌표입니다. */
	OutsideMap
};
