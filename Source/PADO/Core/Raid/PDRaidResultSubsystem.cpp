#include "Core/Raid/PDRaidResultSubsystem.h"

#include "PADO.h"

bool UPDRaidResultSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UPDRaidResultSubsystem::PublishConfirmedResult(const FPDRaidResultPresentation& Result)
{
	if (!Result.RaidId.IsValid())
	{
		UE_LOG(LogPDSession, Warning, TEXT("PD.Raid.ResultPresentation.ClientIgnored: InvalidRaidId"));
		return;
	}
	if (bHasLatestResult && LatestResult.RaidId == Result.RaidId)
	{
		/** 먼저 확정된 성공·실패 결과는 늦은 저장 재시도나 동료 결과로 덮지 않습니다. */
		UE_LOG(LogPDSession, Verbose, TEXT("PD.Raid.ResultPresentation.ClientIgnored: Duplicate Raid=%s"),
			*Result.RaidId.ToString(EGuidFormats::Digits));
		return;
	}
	LatestResult = Result;
	bHasLatestResult = true;
	UE_LOG(LogPDSession, Display,
		TEXT("PD.Raid.ResultPresentation.ClientStored: Raid=%s Extracted=%d EndReason=%s PartyResolved=%d Acquired=%d Final=%d Lost=%d HasKillCount=%d KillCount=%d"),
		*LatestResult.RaidId.ToString(EGuidFormats::Digits), LatestResult.bExtracted,
		PDRaidResultPresentation::ToLogString(LatestResult.EndReason), LatestResult.bPartyResolved,
		LatestResult.AcquiredItemCount, LatestResult.FinalItemCount, LatestResult.LostItemCount,
		LatestResult.bHasKillCount, LatestResult.KillCount);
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
		OnRaidResultChanged.Broadcast(LatestResult);
	}
}
