#include "PDHunterStateTreeTask.h"

#include "PDHunterAIController.h"
#include "StateTreeExecutionContext.h"

EStateTreeRunStatus FPDHunterBehaviorTask::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	Context.GetInstanceData(*this).Elapsed = 0.0f;
	return Cast<APDHunterAIController>(Context.GetOwner()) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDHunterBehaviorTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	APDHunterAIController* Controller = Cast<APDHunterAIController>(Context.GetOwner());
	if (!IsValid(Controller)) return EStateTreeRunStatus::Failed;
	auto& Data = Context.GetInstanceData(*this);
	Data.Elapsed += DeltaTime;
	if (Data.Elapsed >= 0.1f)
	{
		Controller->RefreshBehavior(Data.Elapsed);
		Data.Elapsed = 0.0f;
	}
	return EStateTreeRunStatus::Running;
}
