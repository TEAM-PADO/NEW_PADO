#include "PDHunterStateTreeTask.h"

#include "PDHunterAIController.h"
#include "StateTreeExecutionContext.h"

EStateTreeRunStatus FPDHunterStateTaskBase::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	APDHunterAIController* Controller = Cast<APDHunterAIController>(Context.GetOwner());
	if (!IsValid(Controller)) return EStateTreeRunStatus::Failed;
	// 정지(사망·레이드 종료·빙의 해제) 뒤에는 진입 동작을 하지 않는다. 정리는 컨트롤러의 정지 경로가 맡는다.
	if (Controller->GetBehavior() == EPDHunterBehavior::Stopped) return EStateTreeRunStatus::Running;
	if (Controller->EnterStateTreeBehavior(GetHunterState())) return EStateTreeRunStatus::Running;
	UE_LOG(LogTemp, Warning, TEXT("%s: Hunter state %s could not start."), *Controller->GetName(),
		*StaticEnum<EPDHunterBehavior>()->GetNameStringByValue(static_cast<int64>(GetHunterState())));
	return EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDHunterStateTaskBase::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	APDHunterAIController* Controller = Cast<APDHunterAIController>(Context.GetOwner());
	if (!IsValid(Controller)) return EStateTreeRunStatus::Failed;
	Controller->TickStateTreeBehavior(GetHunterState(), DeltaTime);
	return EStateTreeRunStatus::Running;
}

bool FPDHunterTransitionCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const APDHunterAIController* Controller = Cast<APDHunterAIController>(Context.GetOwner());
	return Controller && Controller->HasTransitionSignal(Signal);
}
