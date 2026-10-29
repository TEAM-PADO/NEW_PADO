#include "PADO/Item/Animation/PDMontageTiming.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/AnimNotify.h"

float PDMontageTiming::GetNotifyTimeOrLength(
	const UAnimMontage* Montage,
	TSubclassOf<UAnimNotify> NotifyClass)
{
	if (!Montage)
	{
		return 0.0f;
	}

	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		if (Event.Notify && NotifyClass && Event.Notify->IsA(NotifyClass))
		{
			return Event.GetTriggerTime();
		}
	}

	return Montage->GetPlayLength();
}
