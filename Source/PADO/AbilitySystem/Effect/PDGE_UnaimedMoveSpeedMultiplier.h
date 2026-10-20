#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "PDGE_UnaimedMoveSpeedMultiplier.generated.h"

/**
 * 조준하지 않을 때의 이동 속도에만 일정 시간 배율을 거는 GE다(긴급 가속 등).
 *
 * 배율은 SetByCaller `Data.MoveSpeed.UnaimedMultiplier`, 지속시간은 `Data.Effect.Duration`으로
 * 받는다. 대상에 하나만 걸리고 다시 걸면 지속시간만 새로 시작한다. 그래서 여러 번 발동해도 배율이
 * 곱해지지 않는다. 조준 중에 배율을 끄는 일은 무브먼트가 한다.
 */
UCLASS(meta = (DisplayName = "PDGE_UnaimedMoveSpeedMultiplier"))
class PADO_API UPDGE_UnaimedMoveSpeedMultiplier : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UPDGE_UnaimedMoveSpeedMultiplier();
};
