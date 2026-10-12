#pragma once

#include "CoreMinimal.h"
#include "PDLifeState.generated.h"

/** 몸의 생명 상태다. 체력이 0이 되면 빈사를 거쳐(설정에 따라 건너뛰고) 사망한다. */
UENUM(BlueprintType)
enum class EPDLifeState : uint8
{
	Alive,

	/** 빈사다. 일반 체력은 0이며 이동과 손 행동을 차단한다. 별도 빈사 체력이 자연 감소·피해로 0이 되면 사망한다. */
	Downed,

	/** 사망이다. 되돌아오지 않는다. 다시 살아나는 것은 새 몸이다. */
	Dead
};
