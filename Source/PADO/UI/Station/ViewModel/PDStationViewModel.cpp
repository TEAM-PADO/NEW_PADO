// Copyright PADO. All Rights Reserved.

#include "UI/Station/ViewModel/PDStationViewModel.h"

#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/GameInstance.h"
#include "Core/Station/Struct/PDStationSnapshot.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Internationalization/StringTable.h"
#include "Engine/LocalPlayer.h"
#include "TimerManager.h"
#include "UI/PDUILog.h"
#include "UI/PDUISubsystem.h"

namespace PDStationViewModel
{
	const TCHAR* const TableId = TEXT("/Game/PADO/UI/Localization/ST_Station.ST_Station");
	constexpr float RetryInterval = 0.25f;
	constexpr int32 MaxRetries = 40;

	/** 네트워크 코어가 보내는 거절 문장의 일부와 화면 문구 키다. 사유 코드가 생기면 코드 비교로 바꾼다. */
	struct FReasonRule
	{
		const TCHAR* Fragment;
		const TCHAR* Key;
	};

	const FReasonRule ReasonRules[] =
	{
		{ TEXT("not a station participant"), TEXT("Station.Reason.NotParticipant") },
		{ TEXT("not a station"), TEXT("Station.Reason.NotStation") },
		{ TEXT("only allowed in an open station"), TEXT("Station.Reason.NotOpen") },
		{ TEXT("Only the station host"), TEXT("Station.Reason.NotHost") },
		{ TEXT("must be ready"), TEXT("Station.Reason.NotAllReady") },
		{ TEXT("still entering"), TEXT("Station.Reason.Entering") },
		{ TEXT("GameFlow is unavailable"), TEXT("Station.Reason.FlowUnavailable") },
		{ TEXT("could not be started"), TEXT("Station.Reason.TravelFailed") },
		// 저장 연동 이후 코어가 한국어 문장으로 보내는 사유다. 교환 완료·나가기 사유에도 "프로필"이 들어가므로
		// 구체적인 문장을 먼저 비교하고, 마지막 "프로필"은 출격 거절로 본다.
		{ TEXT("교환 완료를 확인할 수"), TEXT("Station.Reason.ExchangeNotOpen") },
		{ TEXT("전원 교환 완료 후"), TEXT("Station.Reason.HostNeedsExchange") },
		{ TEXT("나가기가 진행 중"), TEXT("Station.Reason.Leaving") },
		{ TEXT("후 나갈 수 있습니다"), TEXT("Station.Reason.LeaveNotOpen") },
		{ TEXT("명단에 등록된 참가자"), TEXT("Station.Reason.NotParticipant") },
		{ TEXT("참가자만 종료"), TEXT("Station.Reason.NotParticipant") },
		{ TEXT("명단이 아직 동기화"), TEXT("Station.Reason.Syncing") },
		{ TEXT("개인 거점 맵"), TEXT("Station.Reason.BaseUnavailable") },
		{ TEXT("다른 세션 작업"), TEXT("Station.Reason.SessionBusy") },
		{ TEXT("정거장에서만 요청"), TEXT("Station.Reason.NotStation") },
		{ TEXT("개인 저장"), TEXT("Station.Reason.ExitSaveFailed") },
		{ TEXT("개인 프로필을 제출"), TEXT("Station.Reason.ProfileNotReady") },
		{ TEXT("프로필"), TEXT("Station.Reason.PartyProfileNotReady") },
	};

	/** 서버 요청 결과의 종류다. APDPlayerController가 보내는 이름과 같다. */
	const FName ExchangeRequest(TEXT("ExchangeComplete"));
	const FName LeaveRequest(TEXT("Leave"));
	const FName ExitSaveRequest(TEXT("ExitSave"));
}

FText UPDStationViewModel::Text(const TCHAR* Key)
{
	return FText::FromStringTable(PDStationViewModel::TableId, Key, EStringTableLoadingPolicy::FindOrFullyLoad);
}

FText UPDStationViewModel::ReasonText(const FString& Reason, const FName Request)
{
	// 나가기 승인 뒤의 마지막 저장 실패는 문장과 관계없이 저장 실패로 안내한다. 다시 나가기를 누르면 재시도한다.
	if (Request == PDStationViewModel::ExitSaveRequest)
	{
		return Text(TEXT("Station.Reason.ExitSaveFailed"));
	}
	for (const PDStationViewModel::FReasonRule& Rule : PDStationViewModel::ReasonRules)
	{
		if (Reason.Contains(Rule.Fragment))
		{
			return Text(Rule.Key);
		}
	}
	return Text(TEXT("Station.Reason.Unknown"));
}

TArray<FPDStationMemberView> UPDStationViewModel::BuildMembers(const FPDStationSnapshot& Snapshot, const APlayerState* LocalPlayerState)
{
	TArray<FPDStationMemberView> Result;
	for (const FPDStationParticipant& Participant : Snapshot.Participants)
	{
		FPDStationMemberView& Member = Result.AddDefaulted_GetRef();
		const FString PlayerName = Participant.PlayerState ? Participant.PlayerState->GetPlayerName() : FString();
		Member.Name = PlayerName.IsEmpty() ? Text(TEXT("Station.Member.Unknown")) : FText::FromString(PlayerName);
		Member.bReady = Participant.bReady;
		Member.bHost = Participant.bHost;
		Member.bLocal = LocalPlayerState && Participant.PlayerState == LocalPlayerState;
		Member.bExchangeComplete = Participant.bExchangeComplete;
		Member.bLeaving = Participant.bLeaving;
	}
	// 방장을 맨 앞에 두고 나머지는 입장 순서를 유지한다.
	Result.StableSort([](const FPDStationMemberView& A, const FPDStationMemberView& B) { return A.bHost && !B.bHost; });
	return Result;
}

int32 UPDStationViewModel::GetReadyCount() const
{
	return Members.FilterByPredicate([](const FPDStationMemberView& Member) { return Member.bReady; }).Num();
}

bool UPDStationViewModel::AreAllReady() const
{
	return Members.Num() > 0 && GetReadyCount() == Members.Num();
}

bool UPDStationViewModel::CanStartRaid() const
{
	return bInStation && Phase == EPDStationPhase::StationOpen && bLocalHost && AreAllReady() && !bRequestPending;
}

bool UPDStationViewModel::CanToggleReady() const
{
	return bInStation && Phase == EPDStationPhase::StationOpen && !bRequestPending && !bLocalLeaving;
}

bool UPDStationViewModel::AreAllExchangesComplete() const
{
	// 서버(APDStationGameState::AreAllExchangesComplete)와 같이 나가는 중인 참가자가 있으면 아직 닫을 수 없다.
	return Members.Num() > 0 && !Members.ContainsByPredicate([](const FPDStationMemberView& Member)
	{
		return !Member.bExchangeComplete || Member.bLeaving;
	});
}

bool UPDStationViewModel::CanConfirmExchange() const
{
	return bPostRaidExchange && bInStation && Phase == EPDStationPhase::StationOpen && !bRequestPending && !bLocalExchangeComplete && !bLocalLeaving;
}

bool UPDStationViewModel::CanLeaveStation() const
{
	if (!bInStation || bRequestPending)
	{
		return false;
	}
	// 나가기 승인 뒤 마지막 저장이 실패했으면 같은 요청으로 저장을 다시 시도한다. 정거장을 닫는 중이어도 된다.
	if (bExitSaveFailed)
	{
		return true;
	}
	return Phase == EPDStationPhase::StationOpen && !bLocalLeaving && (!bLocalHost || AreAllExchangesComplete());
}

FText UPDStationViewModel::GetStatusText() const
{
	if (!bInStation)
	{
		return Text(TEXT("Station.Status.Unavailable"));
	}

	switch (Phase)
	{
	case EPDStationPhase::Starting:
		return Text(TEXT("Station.Status.Starting"));
	case EPDStationPhase::TravellingToRaid:
		return Text(TEXT("Station.Status.Travelling"));
	case EPDStationPhase::RaidActive:
		return Text(TEXT("Station.Status.InRaid"));
	case EPDStationPhase::ReturningToStation:
	case EPDStationPhase::Settlement:
		return Text(TEXT("Station.Status.Returning"));
	case EPDStationPhase::Closing:
		return Text(TEXT("Station.Status.Closing"));
	case EPDStationPhase::StationOpen:
	default:
		break;
	}

	if (AreAllReady())
	{
		return Text(bLocalHost ? TEXT("Station.Status.AllReadyHost") : TEXT("Station.Status.AllReady"));
	}
	FFormatNamedArguments Args;
	Args.Add(TEXT("Ready"), FText::AsNumber(GetReadyCount()));
	Args.Add(TEXT("Total"), FText::AsNumber(Members.Num()));
	return FText::Format(Text(TEXT("Station.Status.WaitingReady")), Args);
}

void UPDStationViewModel::ClearNotice()
{
	if (!NoticeText.IsEmpty())
	{
		NoticeText = FText::GetEmpty();
		OnStationViewChanged.Broadcast();
	}
}

void UPDStationViewModel::RequestToggleReady()
{
	APDPlayerController* Controller = BoundController.Get();
	if (!Controller)
	{
		NoticeText = Text(TEXT("Station.Reason.NoController"));
		OnStationViewChanged.Broadcast();
		return;
	}
	if (!CanToggleReady())
	{
		return;
	}
	bRequestPending = true;
	NoticeText = FText::GetEmpty();
	Controller->RequestSetStationReady(!bLocalReady);
	OnStationViewChanged.Broadcast();
}

void UPDStationViewModel::RequestStartRaid()
{
	APDPlayerController* Controller = BoundController.Get();
	if (!Controller)
	{
		NoticeText = Text(TEXT("Station.Reason.NoController"));
		OnStationViewChanged.Broadcast();
		return;
	}
	if (!CanStartRaid())
	{
		return;
	}
	bRequestPending = true;
	NoticeText = FText::GetEmpty();
	Controller->RequestStartStationRaid();
	OnStationViewChanged.Broadcast();
}

void UPDStationViewModel::RequestConfirmExchange()
{
	APDPlayerController* Controller = BoundController.Get();
	if (!Controller)
	{
		NoticeText = Text(TEXT("Station.Reason.NoController"));
		OnStationViewChanged.Broadcast();
		return;
	}
	if (!CanConfirmExchange())
	{
		return;
	}
	bRequestPending = true;
	NoticeText = FText::GetEmpty();
	Controller->RequestConfirmStationExchange();
	OnStationViewChanged.Broadcast();
}

bool UPDStationViewModel::RequestLeaveStation()
{
	APDPlayerController* Controller = BoundController.Get();
	if (!Controller || !CanLeaveStation())
	{
		return false;
	}
	bRequestPending = true;
	bExitSaveFailed = false;
	bExitRequested = true;
	NoticeText = FText::GetEmpty();
	Controller->RequestLeaveStation();
	OnStationViewChanged.Broadcast();
	return true;
}

void UPDStationViewModel::OnViewModelInitialized()
{
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UGameInstance* Instance = Player->GetGameInstance())
		{
			BoundFlow = Instance->GetSubsystem<UPDGameFlowSubsystem>();
			if (BoundFlow.IsValid())
			{
				BoundFlow->OnFlowStateChanged.AddUniqueDynamic(this, &ThisClass::HandleFlowStateChanged);
				BoundFlow->OnFlowFailed.AddUniqueDynamic(this, &ThisClass::HandleFlowFailed);
				HandleFlowStateChanged(BoundFlow->GetFlowState());
			}
		}
	}
	BindToWorld();
}

void UPDStationViewModel::OnViewModelDeinitialized()
{
	if (BoundFlow.IsValid())
	{
		BoundFlow->OnFlowStateChanged.RemoveDynamic(this, &ThisClass::HandleFlowStateChanged);
		BoundFlow->OnFlowFailed.RemoveDynamic(this, &ThisClass::HandleFlowFailed);
	}
	BoundFlow.Reset();
	Unbind();
}

void UPDStationViewModel::OnPlayerControllerChanged(APlayerController* NewPlayerController)
{
	// 맵을 옮기면 GameState와 컨트롤러가 바뀌므로 처음부터 다시 연결한다.
	Unbind();
	bRequestPending = false;
	NoticeText = FText::GetEmpty();
	BindToWorld();
}

void UPDStationViewModel::OnWorldChanged()
{
	// Seamless Travel은 컨트롤러를 그대로 두고 GameState만 바꾸므로 여기서 다시 연결한다.
	Unbind();
	bRequestPending = false;
	NoticeText = FText::GetEmpty();
	BindToWorld();
}

void UPDStationViewModel::BindToWorld()
{
	APlayerController* Controller = GetOwningPlayerController();
	UWorld* World = Controller ? Controller->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	if (APDPlayerController* StationController = Cast<APDPlayerController>(Controller); StationController && !BoundController.IsValid())
	{
		BoundController = StationController;
		StationController->OnStationRequestResult.AddUniqueDynamic(this, &ThisClass::HandleRequestResult);
	}

	if (APDStationGameState* State = World->GetGameState<APDStationGameState>())
	{
		StationState = State;
		State->OnStationStateChanged.AddUniqueDynamic(this, &ThisClass::HandleStationStateChanged);
		RetryCount = 0;
		Refresh();
		return;
	}
	if (const APDRaidGameState* Raid = World->GetGameState<APDRaidGameState>(); Raid && Raid->HasMatchStarted())
	{
		bVisitedRaid = true;
	}

	// 정거장이 아닌 맵이거나 GameState가 아직 복제되지 않았다.
	bInStation = false;
	if (World->GetGameState() == nullptr && RetryCount++ < PDStationViewModel::MaxRetries)
	{
		World->GetTimerManager().SetTimer(RetryHandle, FTimerDelegate::CreateUObject(this, &ThisClass::BindToWorld),
			PDStationViewModel::RetryInterval, false);
	}
	OnStationViewChanged.Broadcast();
}

void UPDStationViewModel::HandleFlowStateChanged(EPDGameFlowState NewState)
{
	FlowState = NewState;
	if (NewState == EPDGameFlowState::PersonalBase)
	{
		bVisitedRaid = bPostRaidExchange = bExitRequested = false;
	}
	else if (NewState == EPDGameFlowState::TravelingToRaid || NewState == EPDGameFlowState::RaidLoading)
	{
		bVisitedRaid = bPostRaidExchange = false;
	}
	else if (NewState == EPDGameFlowState::RaidActive)
	{
		bVisitedRaid = true;
		bPostRaidExchange = false;
	}
	else if (NewState == EPDGameFlowState::ReturningToStation && bVisitedRaid)
	{
		bPostRaidExchange = true;
	}
	OnStationViewChanged.Broadcast();
}

void UPDStationViewModel::HandleFlowFailed(const FString& Error)
{
	if (!bExitRequested) return;
	bExitRequested = false;
	bRequestPending = false;
	NoticeText = ReasonText(Error);
	OnStationViewChanged.Broadcast();
}

FText UPDStationViewModel::GetSettlementStatusText() const
{
	if (!bPostRaidExchange) return Text(TEXT("Station.Settlement.Unavailable"));
	if (bExitSaveFailed) return Text(TEXT("Station.Reason.ExitSaveFailed"));
	if (FlowState == EPDGameFlowState::ReturningToPersonalBase) return Text(TEXT("Station.Settlement.Returning"));
	if (FlowState == EPDGameFlowState::ClosingSession) return Text(TEXT("Station.Settlement.Closing"));
	if (Phase == EPDStationPhase::Closing || bLocalLeaving || bExitRequested)
		return Text(TEXT("Station.Settlement.Saving"));
	return Text(AreAllExchangesComplete() ? TEXT("Station.Settlement.AllComplete") : TEXT("Station.Settlement.Waiting"));
}

void UPDStationViewModel::Unbind()
{
	if (APDStationGameState* State = StationState.Get())
	{
		State->OnStationStateChanged.RemoveDynamic(this, &ThisClass::HandleStationStateChanged);
	}
	if (APDPlayerController* Controller = BoundController.Get())
	{
		Controller->OnStationRequestResult.RemoveDynamic(this, &ThisClass::HandleRequestResult);
		if (UWorld* World = Controller->GetWorld())
		{
			World->GetTimerManager().ClearTimer(RetryHandle);
		}
	}
	StationState.Reset();
	BoundController.Reset();
	RetryCount = 0;
	bInStation = false;
	bExitSaveFailed = false;
	Members.Reset();
}

void UPDStationViewModel::Refresh()
{
	const APDStationGameState* State = StationState.Get();
	bInStation = State != nullptr;
	if (State)
	{
		const FPDStationSnapshot Snapshot = State->GetStationSnapshot();
		const APlayerController* Controller = GetOwningPlayerController();
		Members = BuildMembers(Snapshot, Controller ? Controller->PlayerState.Get() : nullptr);
		Phase = Snapshot.Phase;
		if (Phase == EPDStationPhase::ReturningToStation || Phase == EPDStationPhase::Settlement || bVisitedRaid)
		{
			bPostRaidExchange = true;
		}
	}
	else
	{
		Members.Reset();
	}

	const FPDStationMemberView* Local = Members.FindByPredicate([](const FPDStationMemberView& Member) { return Member.bLocal; });
	bLocalReady = Local && Local->bReady;
	bLocalHost = Local && Local->bHost;
	bLocalExchangeComplete = Local && Local->bExchangeComplete;
	bLocalLeaving = Local && Local->bLeaving;
	OnStationViewChanged.Broadcast();
}

void UPDStationViewModel::HandleStationStateChanged()
{
	// 상태가 바뀌었다는 것은 서버가 요청을 반영했다는 뜻이라 대기 표시를 푼다.
	bRequestPending = false;
	Refresh();
}

void UPDStationViewModel::HandleRequestResult(FName Request, bool bSuccess, const FString& Reason)
{
	bRequestPending = false;
	if (bSuccess)
	{
		NoticeText = FText::GetEmpty();
	}
	else
	{
		NoticeText = ReasonText(Reason, Request);
		UE_LOG(LogPDUI, Log, TEXT("Station request %s rejected: %s"), *Request.ToString(), *Reason);

		// 나가기는 Esc 메뉴에서 요청하므로 거절·저장 실패를 그 메뉴에 알려 다시 누를 수 있게 한다.
		if (Request == PDStationViewModel::LeaveRequest || Request == PDStationViewModel::ExitSaveRequest)
		{
			bExitSaveFailed = Request == PDStationViewModel::ExitSaveRequest;
			bExitRequested = false;
			if (UPDUISubsystem* UI = GetOwningLocalPlayer() ? GetOwningLocalPlayer()->GetSubsystem<UPDUISubsystem>() : nullptr)
			{
				UI->NotifyGameExitFailed(NoticeText.ToString());
			}
		}
	}
	OnStationViewChanged.Broadcast();
}
