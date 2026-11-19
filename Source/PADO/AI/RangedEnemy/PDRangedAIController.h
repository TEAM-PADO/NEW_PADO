#pragma once

#include "CoreMinimal.h"
#include "AIController.h"

#include "PDRangedAIController.generated.h"

/** 옛 BP 부모/클래스 리다이렉트 호환용. 실제 원거리 적은 APDRangedEnemyController를 사용한다. */
UCLASS()
class PADO_API APDRangedAIController : public AAIController
{
	GENERATED_BODY()

public:
	APDRangedAIController();
};
