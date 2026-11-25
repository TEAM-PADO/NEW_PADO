#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"

bool UPDStationViewModel::CanReviewLoadout() const
{
	const auto* Region = GetSelectedRegion();
	return CanToggleReady() && !IsLocalReady() && !IsExitVoteActive() && Region && Region->bAvailable;
}

bool UPDStationViewModel::CanRequestHostDeparture() const
{
	const auto* Region = GetSelectedRegion();
	return StationState.IsValid() && CanToggleReady() && bLocalHost && !IsExitVoteActive() && !bDepartureWaiting
		&& BoundController.IsValid() && BoundController->IsLocalController() && Region && Region->bAvailable;
}

void UPDStationViewModel::RequestHostDeparture()
{
	if (!CanRequestHostDeparture()) return;
	bDepartureWaiting=true;
	bDepartureReadyConfirmed=bLocalReady;
	DepartureRegionId=SelectedRegionId;
	DeparturePlayers.Reset();
	for (const auto& Member:Members) DeparturePlayers.Add(Member.PlayerState.Get());
	NoticeText=FText::GetEmpty();
	if (!bLocalReady)
	{
		StationState->GetWorld()->GetTimerManager().SetTimer(DepartureReadyTimeout,this,&ThisClass::HandleDepartureReadyTimeout,15.f,false);
		RequestToggleReady();
	}
	RefreshDeparture();
	OnStationViewChanged.Broadcast();
}

void UPDStationViewModel::RefreshDeparture()
{
	if (!bDepartureWaiting) return;
	const bool bSamePlayers=DeparturePlayers.Num()==Members.Num() && !Members.ContainsByPredicate([this](const auto& Member)
	{
		return Member.bLeaving || !Member.PlayerState || !DeparturePlayers.Contains(Member.PlayerState.Get());
	});
	if (!bInStation || Phase!=EPDStationPhase::StationOpen || !bLocalHost || IsExitVoteActive()
		|| DepartureRegionId!=SelectedRegionId || !bSamePlayers || (bDepartureReadyConfirmed && !bLocalReady))
	{
		ResetDeparture();
		if (bInStation && Phase==EPDStationPhase::StationOpen) NoticeText=Text(TEXT("Station.Departure.Cancelled"));
		return;
	}
	if (bLocalReady)
	{
		bDepartureReadyConfirmed=true;
		StationState->GetWorld()->GetTimerManager().ClearTimer(DepartureReadyTimeout);
	}
	// 다음 틱으로 미뤄 동기 로컬 RPC/스냅샷/준비 응답이 출격 요청에 재진입하지 않게 한다.
	if (CanStartRaid() && !DepartureAdvanceHandle.IsValid())
		DepartureAdvanceHandle=StationState->GetWorld()->GetTimerManager().SetTimerForNextTick(this,&ThisClass::AdvanceDeparture);
}

void UPDStationViewModel::AdvanceDeparture()
{
	DepartureAdvanceHandle.Invalidate();
	if (!bDepartureWaiting) return;
	RefreshDeparture();
	if (!bDepartureWaiting || !CanStartRaid()) return;
	// 결과 대기 전에 의도를 소모한다. 실패·상태 알림으로 자동 재요청하지 않는다.
	ResetDeparture();
	RequestStartRaid();
}

void UPDStationViewModel::ResetDeparture()
{
	if (StationState.IsValid())
	{
		auto& Timers=StationState->GetWorld()->GetTimerManager();
		Timers.ClearTimer(DepartureAdvanceHandle);
		Timers.ClearTimer(DepartureReadyTimeout);
	}
	DepartureAdvanceHandle.Invalidate(); DepartureReadyTimeout.Invalidate();
	bDepartureWaiting=false; bDepartureReadyConfirmed=false;
	DepartureRegionId=NAME_None; DeparturePlayers.Reset();
}

void UPDStationViewModel::HandleDepartureReadyTimeout()
{
	if (!bDepartureWaiting) return;
	ResetDeparture();
	bRequestPending=false;
	NoticeText=Text(TEXT("Station.Departure.ReadyTimeout"));
	OnStationViewChanged.Broadcast();
}
