#pragma once

#include "CoreMinimal.h"

class AActor;

namespace PDItemExchangePolicy
{
	/** Pawn 또는 PlayerState의 바닥 버리기·줍기 허용 여부다. 정거장은 기존 CanExchangeItems를 따른다. */
	PADO_API bool CanExchangeItems(AActor* Participant);
}
