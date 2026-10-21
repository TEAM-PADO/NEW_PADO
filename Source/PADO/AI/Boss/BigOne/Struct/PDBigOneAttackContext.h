// 포함 기능
// - Controller가 공격 선택에 넘기는 현재 표적·시야·마지막 목격 정보(서버 전용, 블루프린트 비노출)
#pragma once

#include "CoreMinimal.h"

class AActor;

struct FPDBigOneAttackContext
{
	/** 현재 활동 가능한 표적. 기절자는 공격 선택 대상이 아니므로 Controller가 넣지 않는다. */
	AActor* Target = nullptr;
	/** 지금 시야에 보이는지. 보이면 부채꼴·도약, 가려졌으면 돌진을 검토한다. */
	bool bTargetVisible = false;
	/** 마지막 목격 기록이 기억 시간 안에 있는지. */
	bool bHasRecentLastSeen = false;
	/** 실제 마지막 목격 시각부터 지난 시간. 보이는 동안은 0에 가깝다. */
	float SecondsSinceLastSeen = 0.0f;
	/** Controller가 기록한 표적의 마지막 목격 위치(표적 캡슐 중심). */
	FVector LastSeenLocation = FVector::ZeroVector;
};
