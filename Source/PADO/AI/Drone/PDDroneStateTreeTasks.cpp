#include "PDDroneStateTreeTasks.h"

#include "PDDroneController.h"
#include "StateTreeExecutionContext.h"

EStateTreeRunStatus FPDDroneStateTaskBase::EnterState(FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& Transition) const
{
	APDDroneController* Controller = Cast<APDDroneController>(Context.GetOwner());
	if (!IsValid(Controller)) return EStateTreeRunStatus::Failed;
	// 정지(사망·빙의 해제) 뒤에는 진입 동작을 하지 않는다. 정리는 컨트롤러의 정지 경로가 맡는다.
	if (Controller->GetBehavior() == EPDDroneBehavior::Stopped) return EStateTreeRunStatus::Running;
	if (Controller->EnterStateTreeBehavior(GetDroneState())) return EStateTreeRunStatus::Running;
	UE_LOG(LogTemp, Warning, TEXT("%s: Drone state %s could not start."), *Controller->GetName(),
		*StaticEnum<EPDDroneBehavior>()->GetNameStringByValue(static_cast<int64>(GetDroneState())));
	return EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPDDroneStateTaskBase::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	APDDroneController* Controller = Cast<APDDroneController>(Context.GetOwner());
	if (!IsValid(Controller)) return EStateTreeRunStatus::Failed;
	Controller->TickStateTreeBehavior(GetDroneState(), DeltaTime);
	return EStateTreeRunStatus::Running;
}

bool FPDDroneTransitionCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const APDDroneController* Controller = Cast<APDDroneController>(Context.GetOwner());
	return Controller && Controller->HasTransitionSignal(Context.GetInstanceData(*this).Signal);
}
