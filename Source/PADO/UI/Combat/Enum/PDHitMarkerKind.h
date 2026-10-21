// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDHitMarkerKind.generated.h"

/** 확정 명중을 보여 주는 히트마커 종류입니다(기획 15번 5-4 "명중 표시"). 색이 아니라 모양과 움직임으로 구분합니다. */
UENUM(BlueprintType)
enum class EPDHitMarkerKind : uint8
{
	/** 피해가 그대로 들어감. X, 짧게 커졌다 사라짐. */
	Penetrated,
	/** 방어구에 막혀 피해가 절반 이하. 속이 빈 ◇, 커지지 않고 남음. 헬멧에 막힌 머리도 여기. 전투의 명중 결과(L-11)가 오면 씁니다. */
	Blocked,
	/** 머리. 굵은 X, 더 크게 튐. 머리 뼈가 없는 대상(빅 원 등)에는 나오지 않습니다. */
	Head
};
