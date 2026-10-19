// 포함 기능
// - BigOne 공격의 진행 단계 구분(예고·비행)
#pragma once

#include "CoreMinimal.h"
#include "PDBigOneAttackPhase.generated.h"

UENUM(BlueprintType)
enum class EPDBigOneAttackPhase : uint8
{
	/** 방향·목표를 고정하고 예고하는 중. 부채꼴은 이 단계만 사용한다. */
	Telegraph,
	/** 도약 비행 중. 실제 착지 또는 중단까지 유지한다. */
	Flight
};
