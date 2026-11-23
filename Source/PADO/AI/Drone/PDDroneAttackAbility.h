// 포함 기능
// - 드론 사격 능력. 순서와 조절 값은 총 AI 공용 연발 능력(UPDAIVolleyAttackAbility)을 그대로 쓴다
// - GA_DroneAttack이 이 클래스를 부모로 써서 BP에 맞춰 둔 연발 값이 그대로 남는다
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/GunAI/PDAIVolleyAttackAbility.h"
#include "PDDroneAttackAbility.generated.h"

UCLASS()
class PADO_API UPDDroneAttackAbility : public UPDAIVolleyAttackAbility
{
	GENERATED_BODY()
};
