#include "Core/Raid/PDRaidResultSubsystem.h"

bool UPDRaidResultSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UPDRaidResultSubsystem::PublishConfirmedResult(const FPDRaidResultPresentation& Result)
{
	if (!Result.RaidId.IsValid())
	{
		return;
	}
	if (bHasLatestResult && LatestResult.RaidId == Result.RaidId)
	{
		/** 먼저 확정된 성공·실패 결과는 늦은 저장 재시도나 동료 결과로 덮지 않습니다. */
		return;
	}
	LatestResult = Result;
	bHasLatestResult = true;
	OnRaidResultChanged.Broadcast(LatestResult);
}

bool UPDRaidResultSubsystem::GetLatestResult(FPDRaidResultPresentation& OutResult) const
{
	OutResult = bHasLatestResult ? LatestResult : FPDRaidResultPresentation();
	return bHasLatestResult;
}

void UPDRaidResultSubsystem::ClearForNewRaid(const FGuid& NewRaidId)
{
	if (bHasLatestResult && NewRaidId.IsValid() && LatestResult.RaidId != NewRaidId)
	{
		LatestResult = FPDRaidResultPresentation();
		bHasLatestResult = false;
	}
}
