#include "Misc/DelayedAutoRegister.h"
#include "Misc/CoreDelegates.h"
#include "Logging/LogMacros.h"
#include "Async/Async.h"
#include "ProfilingDebugging/TraceAuxiliary.h"
#include "StateTreeDelegates.h"
#include "Debugger/StateTreeTraceTypes.h"

#if WITH_STATETREE_TRACE
namespace
{
	FDelegateHandle TraceSessionHandle;
	FDelayedAutoRegisterHelper RegisterStateTreeTraceSession(EDelayedRegisterRunPhase::EndOfEngineInit, []
	{
		TraceSessionHandle = FTraceAuxiliary::OnTraceStarted.AddLambda([](FTraceAuxiliary::EConnectionType, const FString&)
		{
			// A new trace can start outside StateTree's recording controls. Its cached
			// asset IDs must be emitted again; resuming the same trace does not reset them.
			auto Reset = []
			{
				UE::StateTree::Delegates::OnTracingStateChanged.Broadcast(EStateTreeTraceStatus::Cleared);
				UE_LOG(LogTemp, Log, TEXT("[PDStateTreeTrace] Reset asset IDs for recording."));
			};
			if (IsInGameThread()) Reset();
			else AsyncTask(ENamedThreads::GameThread, Reset);
		});
		FCoreDelegates::OnEnginePreExit.AddLambda([]
		{
			FTraceAuxiliary::OnTraceStarted.Remove(TraceSessionHandle);
		});
	});
}
#endif
