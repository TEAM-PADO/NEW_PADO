// 포함 기능
// - 서버가 확정한 근접 공격 단계·시작 시각·고정 방향. 클라이언트 공격 동작에 사용
#pragma once

#include "CoreMinimal.h"
#include "PDZombieAttackState.generated.h"

UENUM(BlueprintType)
enum class EPDZombieAttackPhase : uint8
{
	None,
	/** 준비 동작. 끝나는 순간 타격을 한 번 판정한다. */
	Windup,
	/** 타격 후 후딜. 끝나면 다음 행동을 고른다. */
	Recovery
};

USTRUCT(BlueprintType)
struct FPDZombieAttackState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	EPDZombieAttackPhase Phase = EPDZombieAttackPhase::None;

	/** 현재 단계를 시작한 서버 시각. 늦게 받은 클라이언트가 동작 위치를 맞춘다. */
	UPROPERTY(BlueprintReadOnly)
	float PhaseStartServerTime = 0.0f;

	/** 준비 중에는 시작 순간 표적 방향, 타격 뒤에는 실제로 휘두른(그 순간 바라본) 수평 방향. */
	UPROPERTY(BlueprintReadOnly)
	FVector LockedDirection = FVector::ForwardVector;
};
