#include "PADO/Item/Trait/PDItemDrawTrait.h"

#include "PADO/Item/Animation/PDAnimNotify_DrawComplete.h"
#include "PADO/Item/Animation/PDMontageTiming.h"

float UPDItemDrawTrait::GetReadyTime() const
{
	return PDMontageTiming::GetNotifyTimeOrLength(
		DrawMontage,
		UPDAnimNotify_DrawComplete::StaticClass());
}
