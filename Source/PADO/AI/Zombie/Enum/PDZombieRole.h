// 포함 기능
// - 좀비의 출현 방식. 같은 몸과 행동을 쓰고 복귀·수량 관리만 다르다
#pragma once

#include "CoreMinimal.h"
#include "PDZombieRole.generated.h"

UENUM(BlueprintType)
enum class EPDZombieRole : uint8
{
	/** 레벨에 미리 배치한 일반 좀비. 수색 실패 후 원래 자리로 돌아간다. */
	Placed,
	/** 소음으로 생성 포인트에서 나온 일반 좀비. 출발 포인트로 돌아가면 사라진다. */
	NoiseSpawned,
	/** 빅원이 파견한 방해 좀비. 목표를 계속 추적한다. */
	Disruptor
};
