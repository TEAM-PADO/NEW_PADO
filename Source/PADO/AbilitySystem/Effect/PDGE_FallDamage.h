#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "PDGE_FallDamage.generated.h"

/** 낙하 피해다. 공격력·방어력을 거치지 않고 Damage 메타 속성으로 기존 체력·사망 처리를 사용한다. */
UCLASS(meta = (DisplayName = "PDGE_FallDamage"))
class PADO_API UPDGE_FallDamage : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UPDGE_FallDamage();
};
