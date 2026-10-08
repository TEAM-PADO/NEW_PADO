#pragma once

#include "CoreMinimal.h"
#include "PDStationPhase.generated.h"

/** 서버가 승인한 정거장 및 출격의 진행 단계입니다. */
UENUM(BlueprintType)
enum class EPDStationPhase : uint8
{
	StationOpen,
	Starting,
	TravellingToRaid,
	RaidActive,
	ReturningToStation,
	Settlement,
	Closing
};
