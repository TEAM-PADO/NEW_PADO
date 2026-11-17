#include "PDZombieStatsData.h"

#if WITH_EDITOR
FPDZombieStatsEdited UPDZombieStatsData::OnEdited;

void UPDZombieStatsData::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	OnEdited.Broadcast(*this);
}
#endif
