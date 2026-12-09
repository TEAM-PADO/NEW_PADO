#include "PADO/Item/Animation/PDAnimNotify_UseSound.h"

#include "Animation/AnimMontage.h"

FString UPDAnimNotify_UseSound::GetNotifyName_Implementation() const
{
	return TEXT("PD Use Sound");
}

float UPDAnimNotify_UseSound::FindFraction(const UAnimMontage* Montage)
{
	const float Length = Montage ? Montage->GetPlayLength() : 0.0f;
	if (Length <= 0.0f)
	{
		return 0.0f;
	}

	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		if (Event.Notify && Event.Notify->IsA<UPDAnimNotify_UseSound>())
		{
			return FMath::Clamp(Event.GetTriggerTime() / Length, 0.0f, 1.0f);
		}
	}

	return 0.0f;
}
