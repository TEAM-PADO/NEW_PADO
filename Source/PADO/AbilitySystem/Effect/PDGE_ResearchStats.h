#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "PDGE_ResearchStats.generated.h"

/**
 * 플레이어의 속성 연구 전체를 담는 무한 지속 효과 하나다. 항목마다 SetByCaller 태그로 값을 받는다.
 * 어떤 항목이 어느 속성에 들어가는지는 UPDResearchComponent::GetEffects()가 정한다.
 * 단계가 바뀌면 걸려 있는 이 효과의 값만 바꾼다.
 */
UCLASS()
class PADO_API UPDGE_ResearchStats : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UPDGE_ResearchStats();
};
