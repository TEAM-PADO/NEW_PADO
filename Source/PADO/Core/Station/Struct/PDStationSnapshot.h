#pragma once

#include "CoreMinimal.h"
#include "Core/Station/Enum/PDStationPhase.h"
#include "Core/Station/Struct/PDStationParticipant.h"
#include "PDStationSnapshot.generated.h"

/** 단계와 참가자 정보를 같은 복제 프로퍼티로 전달하는 정거장 상태입니다. */
USTRUCT(BlueprintType)
struct FPDStationSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	EPDStationPhase Phase = EPDStationPhase::StationOpen;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	TArray<FPDStationParticipant> Participants;

	UPROPERTY(BlueprintReadOnly, Category = "PADO|Station")
	bool bAdmissionOpen = true;
};
