// Copyright PADO. All Rights Reserved.

#include "UI/Station/ViewModel/PDStationViewModel.h"

#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Station/Struct/PDStationSnapshot.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Internationalization/StringTable.h"
#include "TimerManager.h"
#include "UI/PDUILog.h"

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
		// 저장 연동 이후 코어가 한국어 문장으로 보내는 사유다. 준비 거절을 출격 거절보다 먼저 비교한다.
		{ TEXT("개인 프로필을 제출"), TEXT("Station.Reason.ProfileNotReady") },
		{ TEXT("프로필"), TEXT("Station.Reason.PartyProfileNotReady") },
	};
}

FText UPDStationViewModel::Text(const TCHAR* Key)
{
	return FText::FromStringTable(PDStationViewModel::TableId, Key, EStringTableLoadingPolicy::FindOrFullyLoad);
}

FText UPDStationViewModel::ReasonText(const FString& Reason)
{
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
	return bInStation && Phase == EPDStationPhase::StationOpen && !bRequestPending;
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

void UPDStationViewModel::OnViewModelInitialized()
{
	BindToWorld();
}

void UPDStationViewModel::OnViewModelDeinitialized()
{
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

	// 정거장이 아닌 맵이거나 GameState가 아직 복제되지 않았다.
	bInStation = false;
	if (World->GetGameState() == nullptr && RetryCount++ < PDStationViewModel::MaxRetries)
	{
		World->GetTimerManager().SetTimer(RetryHandle, FTimerDelegate::CreateUObject(this, &ThisClass::BindToWorld),
			PDStationViewModel::RetryInterval, false);
	}
	OnStationViewChanged.Broadcast();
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
	}
	else
	{
		Members.Reset();
	}

	const FPDStationMemberView* Local = Members.FindByPredicate([](const FPDStationMemberView& Member) { return Member.bLocal; });
	bLocalReady = Local && Local->bReady;
	bLocalHost = Local && Local->bHost;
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
		NoticeText = ReasonText(Reason);
		UE_LOG(LogPDUI, Log, TEXT("Station request %s rejected: %s"), *Request.ToString(), *Reason);
	}
	OnStationViewChanged.Broadcast();
}
