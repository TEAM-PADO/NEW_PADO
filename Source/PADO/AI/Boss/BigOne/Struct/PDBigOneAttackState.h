// 포함 기능
// - 서버가 확정한 BigOne 공격 상태와 고정 방향. 클라이언트 예고 표시에 사용
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/Boss/BigOne/Enum/PDBigOneAttackPattern.h"
#include "PDBigOneAttackState.generated.h"

USTRUCT(BlueprintType)
struct FPDBigOneAttackState
{
	GENERATED_BODY()

	/** None이면 진행 중인 공격이 없다. 예고 표시는 None이 되면 제거한다. */
	UPROPERTY(BlueprintReadOnly)
	EPDBigOneAttackPattern Pattern = EPDBigOneAttackPattern::None;

	/** 공격을 결정한 순간 고정한 수평 방향. 예고·실행 중 바뀌지 않는다. */
	UPROPERTY(BlueprintReadOnly)
	FVector LockedDirection = FVector::ForwardVector;
};
