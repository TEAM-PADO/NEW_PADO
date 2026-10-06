#include "PDAIStateTreeTasks.h"
#include "PDRangedEnemyController.h"
#include "PDRangedEnemy.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeAsyncExecutionContext.h"

EStateTreeRunStatus FPDAIObserveTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller)) return EStateTreeRunStatus::Failed;
	Data.bHasVisibleTarget = Data.Controller->HasVisibleTarget();
	Data.bHasNoise = Data.Controller->HasNoiseToInvestigate();
	Data.NoiseLocation = Data.Controller->GetInvestigateLocation();
	Data.ListenerHandle = Data.Controller->OnDecisionChanged.AddLambda([WeakContext = Context.MakeWeakExecutionContext()]()
	{
		const FStateTreeStrongExecutionContext StrongContext = WeakContext.MakeStrongExecutionContext();
		if (FInstanceDataType* Current = StrongContext.GetInstanceDataPtr<FInstanceDataType>())
		{
			Current->bHasVisibleTarget = Current->Controller->HasVisibleTarget();
			Current->bHasNoise = Current->Controller->HasNoiseToInvestigate();
			Current->NoiseLocation = Current->Controller->GetInvestigateLocation();
			StrongContext.BroadcastDelegate(Current->OnDecisionChanged);
		}
	});
	return EStateTreeRunStatus::Running;
}

void FPDAIObserveTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Controller)) Data.Controller->OnDecisionChanged.Remove(Data.ListenerHandle);
}

EStateTreeRunStatus FPDAIAttackTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller) || !IsValid(Data.Enemy)) return EStateTreeRunStatus::Failed;
	return Data.Enemy->StartAttack(Data.Controller->GetCurrentTarget()) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

void FPDAIAttackTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.Enemy)) Data.Enemy->StopAttack();
}

EStateTreeRunStatus FPDAIClearNoiseTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!IsValid(Data.Controller)) return EStateTreeRunStatus::Failed;
	Data.Controller->ClearInvestigateNoise();
	return EStateTreeRunStatus::Succeeded;
}
