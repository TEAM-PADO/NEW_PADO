#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "PDGE_TimedAction.generated.h"

/**
 * 시간 행동(재장전, 회복품 사용 등)이 진행 중이라는 상태 GE다.
 *
 * 진행 시간은 SetByCaller `Data.TimedAction.Duration`으로, 진행 중 이동 속도 배율은
 * `Data.MoveSpeed.Multiplier`로(1이면 그대로), `State.TimedAction` 태그는
 * Spec의 DynamicGrantedTags로 받는다. 서버가 붙이고 행동이 끝나면 직접 뗀다. 소유자에게
 * 복제되므로 진행 막대가 남은 시간을 읽는다. 행동의 완료는 이 GE의 만료가 아니라 행동이
 * 정한다. 적용은 UPDAbilitySystemComponent::BeginTimedActionState가 한다.
 */
UCLASS(meta = (DisplayName = "PDGE_TimedAction"))
class PADO_API UPDGE_TimedAction : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UPDGE_TimedAction();
};
