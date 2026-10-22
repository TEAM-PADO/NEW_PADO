#pragma once

#include "CoreMinimal.h"
#include "Core/Station/PDStationGameMode.h"
#include "PDStationDepartureTestReceiver.generated.h"

/** 실제 서버 출격 승인을 관찰한다. 자동화 월드를 보존하려고 이동 수신부만 대체한다. */
UCLASS()
class UPDStationDepartureTestReceiver : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY() TObjectPtr<APDStationGameMode> Mode;
	int32 ApprovedStarts=0;
	int32 StartResults=0;
	UFUNCTION() void HandleApproved()
	{
		++ApprovedStarts;
		Mode->MarkTravelToRaid();
	}
	UFUNCTION() void HandleResult(FName Request, bool bSuccess, const FString& Reason)
	{
		if (Request==TEXT("Start")) ++StartResults;
	}
};
