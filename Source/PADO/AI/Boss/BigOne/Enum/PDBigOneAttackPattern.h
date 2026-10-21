// 포함 기능
// - BigOne이 진행 중인 공격 패턴 구분
#pragma once

#include "CoreMinimal.h"
#include "PDBigOneAttackPattern.generated.h"

UENUM(BlueprintType)
enum class EPDBigOneAttackPattern : uint8
{
	None,
	Cone,
	Leap,
	Charge
};
