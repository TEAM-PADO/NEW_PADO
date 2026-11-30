#include "PDSentryStateTreeTasks.h"

#include "PDSentryController.h"
#include "StateTreeExecutionContext.h"

EStateTreeRunStatus FPDSentryStateTaskBase::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	APDSentryController* Controller = Cast<APDSentryController>(Context.GetOwner());
	if (!IsValid(Controller)) return EStateTreeRunStatus::Failed;
	// 정지(사망·빙의 해제) 뒤에는 진입 동작을 하지 않는다. 정리는 컨트롤러의 정지 경로가 맡는다.
	if (Controller->IsBehaviorStopped()) return EStateTreeRunStatus::Running;
	if (Controller->EnterStateTreeBehavior(GetSentryState())) return EStateTreeRunStatus::Running;
	UE_LOG(LogTemp, Warning, TEXT("%s: Sentry state %s could not start."), *Controller->GetName(),
		*StaticEnum<EPDSentryBehavior>()->GetNameStringByValue(static_cast<int64>(GetSentryState())));
	return EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDSentryStateTaskBase::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	APDSentryController* Controller = Cast<APDSentryController>(Context.GetOwner());
	if (!IsValid(Controller)) return EStateTreeRunStatus::Failed;
	Controller->TickStateTreeBehavior(GetSentryState(), DeltaTime);
	return EStateTreeRunStatus::Running;
}

bool FPDSentryTransitionCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const APDSentryController* Controller = Cast<APDSentryController>(Context.GetOwner());
	return Controller && Controller->HasTransitionSignal(Context.GetInstanceData(*this).Signal);
}
