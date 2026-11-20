// 포함 기능
// - 서버가 확정한 근접 공격 단계·시작 시각·고정 방향. 클라이언트 공격 동작에 사용
#pragma once

#include "CoreMinimal.h"
#include "PDZombieAttackState.generated.h"

class UAnimMontage;

/** 공격 동작 하나. 휘두르는 순간이 준비 끝(타격 판정)에 오도록 재생 시작 지점을 옮겨 재생한다. */
USTRUCT(BlueprintType)
struct FPDZombieAttackAnim
{
	GENERATED_BODY()

	/** 상체(UpperBody 슬롯) 공격 몽타주. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<UAnimMontage> Montage;

	/** 원래 속도로 재생할 때 휘두르는 순간(몽타주 시간, 초). 0이면 처음부터 원래 속도로 재생한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0", Units="s"))
	float StrikeSeconds = 0.0f;

	/** 이 몽타주 시간에 동작을 풀어(0.3초) 평소 자세로 돌아간다. 반복 동작을 한 번만 휘두르게 한다. 0이면 끝까지 재생한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.0", Units="s"))
	float EndSeconds = 0.0f;
};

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

	/** 이번 공격에 고른 동작(APDZombie::AttackAnims 순번). 모든 기기가 같은 동작을 재생한다. */
	UPROPERTY(BlueprintReadOnly)
	uint8 AnimIndex = 0;

	/** 이번 공격 동작을 좌우 반전해 재생한다(왼손 동작 → 오른손). */
	UPROPERTY(BlueprintReadOnly)
	bool bMirrored = false;

	/** 이번 공격은 돌 던지기다(투척 좀비). 준비가 끝나는 순간 근접 판정 대신 돌을 던진다. 동작은 APDZombie::ThrowAnims에서 고른다. */
	UPROPERTY(BlueprintReadOnly)
	bool bThrow = false;

	/** 걷던 중에 시작한 던지기다. 멈추지 않고 걸으며 던진다(투척 좀비, 추적 이동이 이어짐). */
	UPROPERTY(BlueprintReadOnly)
	bool bWhileMoving = false;
};
