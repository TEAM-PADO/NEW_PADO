#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "PDHunterStateTreeTask.generated.h"

USTRUCT()
struct FPDHunterBehaviorTaskData
{
	GENERATED_BODY()
	float Elapsed = 0.0f;
};

/** StateTree에서 기존 사냥꾼 판단을 0.1초마다 실행한다. */
USTRUCT(meta=(DisplayName="Hunter Behavior", Category="PADO|Boss|Hunter"))
struct FPDHunterBehaviorTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FPDHunterBehaviorTaskData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
};
