// 포함 기능
// - 서버가 확정한 BigOne 공격 상태와 고정 방향·착지점. 클라이언트 예고 표시에 사용
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/Boss/BigOne/Enum/PDBigOneAttackPattern.h"
#include "PADO/AI/Boss/BigOne/Enum/PDBigOneAttackPhase.h"
#include "PDBigOneAttackState.generated.h"

USTRUCT(BlueprintType)
struct FPDBigOneAttackState
{
	GENERATED_BODY()

	/** None이면 진행 중인 공격이 없다. 예고 표시는 None이 되면 제거한다. */
	UPROPERTY(BlueprintReadOnly)
	EPDBigOneAttackPattern Pattern = EPDBigOneAttackPattern::None;

	/** 예고 중인지, 도약 비행 중인지. Pattern이 None이면 의미가 없다. */
	UPROPERTY(BlueprintReadOnly)
	EPDBigOneAttackPhase Phase = EPDBigOneAttackPhase::Telegraph;

	/** 공격을 결정한 순간 고정한 수평 방향. 예고·실행 중 바뀌지 않는다. */
	UPROPERTY(BlueprintReadOnly)
	FVector LockedDirection = FVector::ForwardVector;

	/** 도약의 고정 착지점(지면 위치). 결정 순간부터 착지까지 바뀌지 않는다. 부채꼴에서는 사용하지 않는다. */
	UPROPERTY(BlueprintReadOnly)
	FVector LockedGoal = FVector::ZeroVector;
};
