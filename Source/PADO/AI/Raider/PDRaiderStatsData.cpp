#include "PDRaiderStatsData.h"

#if WITH_EDITOR
FPDRaiderStatsEdited UPDRaiderStatsData::OnEdited;

void UPDRaiderStatsData::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	OnEdited.Broadcast(*this);
}
#endif
