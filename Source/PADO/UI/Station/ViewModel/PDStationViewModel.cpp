// Copyright PADO. All Rights Reserved.

#include "UI/Station/ViewModel/PDStationViewModel.h"

#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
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
		// 저장 연동 이후 코어가 한국어 문장으로 보내는 사유다. 나가기·투표 사유에도 "프로필"이 들어갈 수 있으므로
		// 구체적인 문장을 먼저 비교하고, 마지막 "프로필"은 출격 거절로 본다.
		{ TEXT("종료 투표가 이미 진행 중"), TEXT("Station.Reason.VoteInProgress") },
		{ TEXT("지나야 다시 요청"), TEXT("Station.Reason.VoteRetryWait") },
		{ TEXT("진행 중인 투표에 대한 응답만"), TEXT("Station.Reason.VoteExpired") },
		{ TEXT("호스트만 현재 진행 중인 종료 투표"), TEXT("Station.Reason.NotHost") },
		{ TEXT("나가기가 진행 중"), TEXT("Station.Reason.Leaving") },
		{ TEXT("본인 레이드에서만"), TEXT("Station.Reason.RaidLeaveNotAllowed") },
		{ TEXT("레이드에서만 요청"), TEXT("Station.Reason.RaidLeaveNotAllowed") },
		{ TEXT("유효한 메인 메뉴 설정"), TEXT("Station.Reason.BaseUnavailable") },
		{ TEXT("후 나갈 수 있습니다"), TEXT("Station.Reason.LeaveNotOpen") },
		{ TEXT("명단에 등록된 참가자"), TEXT("Station.Reason.NotParticipant") },
		{ TEXT("참가자만 종료"), TEXT("Station.Reason.NotParticipant") },
		{ TEXT("명단이 아직 동기화"), TEXT("Station.Reason.Syncing") },
		{ TEXT("메뉴 맵"), TEXT("Station.Reason.BaseUnavailable") },
		{ TEXT("다른 세션 작업"), TEXT("Station.Reason.SessionBusy") },
		{ TEXT("정거장에서만 요청"), TEXT("Station.Reason.NotStation") },
		{ TEXT("개인 저장"), TEXT("Station.Reason.ExitSaveFailed") },
		{ TEXT("개인 프로필을 제출"), TEXT("Station.Reason.ProfileNotReady") },
		{ TEXT("프로필"), TEXT("Station.Reason.PartyProfileNotReady") },
	};

	/** 서버 요청 결과의 종류다. APDPlayerController가 보내는 이름과 같다. */
	const FName LeaveRequest(TEXT("Leave"));
	const FName ExitSaveRequest(TEXT("ExitSave"));

	/** 남은 초를 올림한 정수로 보인다. 0.2초가 남아도 "1초"로 보여 막 끝난 것처럼 보이지 않게 한다. */
	FText Seconds(float Value)
	{
		return FText::AsNumber(FMath::Max(0, FMath::CeilToInt(Value)));
	}
}

FText UPDStationViewModel::Text(const TCHAR* Key)
{
	return FText::FromStringTable(PDStationViewModel::TableId, Key, EStringTableLoadingPolicy::FindOrFullyLoad);
}

FText UPDStationViewModel::ReasonText(const FString& Reason, const FName Request)
{
	// 종료 저장은 이동을 막지 않는다. 실패는 마지막으로 완료된 저장만 남는다는 뜻이라 문장과 관계없이 그렇게 안내한다.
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
		Member.PlayerState = Participant.PlayerState;
		const FString PlayerName = Participant.PlayerState ? Participant.PlayerState->GetPlayerName() : FString();
		Member.Name = PlayerName.IsEmpty() ? Text(TEXT("Station.Member.Unknown")) : FText::FromString(PlayerName);
		Member.bReady = Participant.bReady;
		Member.bHost = Participant.bHost;
		Member.bLocal = LocalPlayerState && Participant.PlayerState == LocalPlayerState;
		Member.ExitVoteResponse = Participant.ExitVoteResponse;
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

float UPDStationViewModel::GetExitVoteRemainingSeconds() const
{
	const APDStationGameState* State = StationState.Get();
	return State && IsExitVoteActive() ? FMath::Max(0.f, State->GetExitVoteRemainingSeconds()) : 0.f;
}

float UPDStationViewModel::GetExitVoteRetrySeconds() const
{
	const APDStationGameState* State = StationState.Get();
	return State ? FMath::Max(0.f, State->GetExitVoteRetryRemainingSeconds()) : 0.f;
}

int32 UPDStationViewModel::GetExitVoteAgreeCount() const
{
	return Members.FilterByPredicate([](const FPDStationMemberView& Member)
	{
		return !Member.bLeaving && Member.ExitVoteResponse == EPDStationExitVoteResponse::Agree;
	}).Num();
}

int32 UPDStationViewModel::GetExitVoteVoterCount() const
{
	return Members.FilterByPredicate([](const FPDStationMemberView& Member) { return !Member.bLeaving; }).Num();
}

bool UPDStationViewModel::CanStartExitVote() const
{
	return bInStation && Phase == EPDStationPhase::StationOpen && bLocalHost && !bRequestPending && !bLocalLeaving
		&& !IsExitVoteActive() && GetExitVoteRetrySeconds() <= 0.f;
}

bool UPDStationViewModel::CanRespondExitVote() const
{
	return IsExitVoteActive() && Phase == EPDStationPhase::StationOpen && !bLocalHost && !bLocalLeaving && !bRequestPending;
}

bool UPDStationViewModel::CanCancelExitVote() const
{
	return IsExitVoteActive() && bLocalHost && !bRequestPending;
}

bool UPDStationViewModel::CanStartRaid() const
{
	// 서버 판정과 같은 조건(정거장 열림·입장 가능·방장 존재·전원 준비)을 GameState에서 읽는다.
	const APDStationGameState* State = StationState.Get();
	const bool bServerAllows = State ? State->CanHostStartRaid() : AreAllReady();
	return bInStation && Phase == EPDStationPhase::StationOpen && bLocalHost && bServerAllows && !bRequestPending && !bDepartureStartPending && !IsExitVoteActive() && !IsSelectionPending();
}

bool UPDStationViewModel::CanToggleReady() const
{
	return bInStation && Phase == EPDStationPhase::StationOpen && !bRequestPending && !bDepartureStartPending && !bLocalLeaving && !IsSelectionPending();
}

bool UPDStationViewModel::CanLeaveStation() const
{
	if (!bInStation || bRequestPending || bExitRequested)
	{
		return false;
	}
	if (const auto* Flow = BoundFlow.Get(); Flow && Flow->CanRetryApprovedMenuReturn()) return true;
	// 방장의 나가기는 종료 투표 시작이다. 일반 참가자는 투표 중에도 혼자 나갈 수 있고 서버가 투표 대상에서 뺀다.
	return bLocalHost ? CanStartExitVote() : Phase == EPDStationPhase::StationOpen && !bLocalLeaving;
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

	if (IsExitVoteActive())
	{
		return FText::Format(Text(TEXT("Station.Status.ExitVote")), PDStationViewModel::Seconds(GetExitVoteRemainingSeconds()));
	}
	if (AreAllReady())
	{
		return Text(bLocalHost ? TEXT("Station.Status.AllReadyHost") : TEXT("Station.Status.AllReady"));
	}
	FFormatNamedArguments Args;
	Args.Add(TEXT("Ready"), FText::AsNumber(GetReadyCount()));
	Args.Add(TEXT("Total"), FText::AsNumber(Members.Num()));
	return FText::Format(Text(bDepartureWaiting ? TEXT("Station.Departure.Waiting") : TEXT("Station.Status.WaitingReady")), Args);
}

FText UPDStationViewModel::GetExitVoteStatusText() const
{
	if (!bInStation) return Text(TEXT("Station.Status.Unavailable"));
	if (FlowState == EPDGameFlowState::ReturningToMainMenu || bLocalLeaving) return Text(TEXT("Station.Vote.Returning"));
	if (FlowState == EPDGameFlowState::ClosingSession || Phase == EPDStationPhase::Closing) return Text(TEXT("Station.Vote.Closing"));
	if (Phase != EPDStationPhase::StationOpen) return Text(TEXT("Station.Vote.NotOpen"));

	if (IsExitVoteActive())
	{
		FFormatNamedArguments Args;
		Args.Add(TEXT("Agree"), FText::AsNumber(GetExitVoteAgreeCount()));
		Args.Add(TEXT("Total"), FText::AsNumber(GetExitVoteVoterCount()));
		Args.Add(TEXT("Seconds"), PDStationViewModel::Seconds(GetExitVoteRemainingSeconds()));
		const TCHAR* Key = bLocalHost ? TEXT("Station.Vote.WaitingHost")
			: LocalExitVoteResponse == EPDStationExitVoteResponse::Agree ? TEXT("Station.Vote.WaitingAgreed")
			: TEXT("Station.Vote.Asking");
		return FText::Format(Text(Key), Args);
	}

	switch (ExitVoteState)
	{
	case EPDStationExitVoteState::Approved: return Text(TEXT("Station.Vote.Approved"));
	case EPDStationExitVoteState::Rejected: return Text(TEXT("Station.Vote.Rejected"));
	case EPDStationExitVoteState::Cancelled: return Text(TEXT("Station.Vote.Cancelled"));
	case EPDStationExitVoteState::TimedOut: return Text(TEXT("Station.Vote.TimedOut"));
	case EPDStationExitVoteState::ParticipantJoined: return Text(TEXT("Station.Vote.ParticipantJoined"));
	case EPDStationExitVoteState::Invalidated: return Text(TEXT("Station.Vote.Invalidated"));
	case EPDStationExitVoteState::Idle:
	case EPDStationExitVoteState::Voting:
	default:
		return Text(bLocalHost ? TEXT("Station.Vote.IdleHost") : TEXT("Station.Vote.Idle"));
	}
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
	if (bLocalReady) ResetDeparture();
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
	bDepartureStartPending = true;
	bRequestPending = true;
	NoticeText = FText::GetEmpty();
	Controller->RequestStartStationRaid();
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
	// 방장은 투표만 시작하고 아직 떠나지 않는다. 승인되면 서버가 모두를 함께 돌려보낸다.
	auto* Flow = BoundFlow.Get();
	bExitRequested = !bLocalHost || (Flow && Flow->CanRetryApprovedMenuReturn());
	NoticeText = FText::GetEmpty();
	// 가이드의 통합 나가기다. 승인 뒤 이동이 실패했으면 같은 승인으로 복귀를 다시 시도한다.
	if (Flow)
	{
		Flow->RequestLeaveSession();
	}
	else
	{
		Controller->RequestLeaveStation();
	}
	OnStationViewChanged.Broadcast();
	return true;
}

bool UPDStationViewModel::RequestStartExitVote()
{
	return CanStartExitVote() && RequestLeaveStation();
}

void UPDStationViewModel::RequestRespondExitVote(const bool bAgree)
{
	APDPlayerController* Controller = BoundController.Get();
	if (!Controller || !CanRespondExitVote())
	{
		return;
	}
	bRequestPending = true;
	NoticeText = FText::GetEmpty();
	// 현재 투표 ID로만 응답한다. 이전 투표에 늦게 도착한 응답은 서버가 거절한다.
	Controller->RequestRespondStationExitVote(ExitVoteId, bAgree);
	OnStationViewChanged.Broadcast();
}

void UPDStationViewModel::RequestCancelExitVote()
{
	APDPlayerController* Controller = BoundController.Get();
	if (!Controller || !CanCancelExitVote())
	{
		return;
	}
	bRequestPending = true;
	NoticeText = FText::GetEmpty();
	Controller->RequestCancelStationExitVote(ExitVoteId);
	OnStationViewChanged.Broadcast();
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
				BoundFlow->OnFlowFailureDetailed.AddUniqueDynamic(this, &ThisClass::HandleFlowFailureDetailed);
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
		BoundFlow->OnFlowFailureDetailed.RemoveDynamic(this, &ThisClass::HandleFlowFailureDetailed);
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
		StationController->OnStationRegionResult.AddUniqueDynamic(this, &ThisClass::HandleRegionResult);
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

void UPDStationViewModel::HandleFlowStateChanged(EPDGameFlowState NewState)
{
	FlowState = NewState;
	if (NewState == EPDGameFlowState::MainMenu)
	{
		bExitRequested = false;
	}
	OnStationViewChanged.Broadcast();
}

void UPDStationViewModel::HandleFlowFailureDetailed(const FPDSessionOperationResult& Result)
{
	// 상세 이벤트에는 검색·참가 실패도 포함된다. 현재 개인 나가기 문맥만 처리한다.
	if (!bExitRequested || !BoundFlow.IsValid() || !Result.RequestId.IsValid()
		|| Result.RequestId != BoundFlow->GetActiveRequestId()
		|| (Result.Operation != EPDSessionOperation::Leave && Result.Operation != EPDSessionOperation::ReturnToMenu
			&& Result.Operation != EPDSessionOperation::Connection)
		|| Result.Code == EPDSessionResultCode::None || Result.Code == EPDSessionResultCode::Success) return;
	bExitRequested = false;
	bRequestPending = false;
	NoticeText = LeaveFailureText(Result.Code);
	UE_LOG(LogPDUI, Log, TEXT("Station GameFlow failure %s/%s Request=%s: %s"),
		*UEnum::GetValueAsString(Result.Operation), *UEnum::GetValueAsString(Result.Code),
		*Result.RequestId.ToString(), *Result.Error);
	if (auto* Player = GetOwningLocalPlayer())
		if (auto* UI = Player->GetSubsystem<UPDUISubsystem>()) UI->NotifyGameExitFailed(NoticeText.ToString());
	OnStationViewChanged.Broadcast();
}

FText UPDStationViewModel::LeaveFailureText(const EPDSessionResultCode Code)
{
	const TCHAR* Key = TEXT("Station.Reason.Unknown");
	switch (Code)
	{
	case EPDSessionResultCode::OperationInProgress: Key = TEXT("Station.Reason.SessionBusy"); break;
	case EPDSessionResultCode::InvalidMapConfiguration: Key = TEXT("Station.Reason.BaseUnavailable"); break;
	case EPDSessionResultCode::TravelFailed: Key = TEXT("Station.Reason.TravelFailed"); break;
	case EPDSessionResultCode::ServiceUnavailable:
	case EPDSessionResultCode::LocalPlayerUnavailable: Key = TEXT("Station.Reason.FlowUnavailable"); break;
	case EPDSessionResultCode::ProfileNotReady: Key = TEXT("Station.Reason.ProfileNotReady"); break;
	case EPDSessionResultCode::NotHost: Key = TEXT("Station.Reason.NotHost"); break;
	default: break;
	}
	return Text(Key);
}

void UPDStationViewModel::Unbind()
{
	bExitRequested = false;
	ResetDeparture();
	bDepartureStartPending = false;
	ResetSelection();
	if (APDStationGameState* State = StationState.Get())
	{
		State->OnStationStateChanged.RemoveDynamic(this, &ThisClass::HandleStationStateChanged);
	}
	if (APDPlayerController* Controller = BoundController.Get())
	{
		Controller->OnStationRequestResult.RemoveDynamic(this, &ThisClass::HandleRequestResult);
		Controller->OnStationRegionResult.RemoveDynamic(this, &ThisClass::HandleRegionResult);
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
	ExitVoteId.Invalidate();
	ExitVoteState = EPDStationExitVoteState::Idle;
	LocalExitVoteResponse = EPDStationExitVoteResponse::Pending;
}

void UPDStationViewModel::Refresh()
{
	const APDStationGameState* State = StationState.Get();
	bInStation = State != nullptr;
	if (State)
	{
		const FPDStationSnapshot Snapshot = State->GetStationSnapshot();
		const APlayerController* Controller = BoundController.Get();
		Members = BuildMembers(Snapshot, Controller ? Controller->PlayerState.Get() : nullptr);
		Phase = Snapshot.Phase;
		ExitVoteId = Snapshot.ExitVoteId;
		ExitVoteState = Snapshot.ExitVoteState;
	}
	else
	{
		Members.Reset();
		ExitVoteId.Invalidate();
		ExitVoteState = EPDStationExitVoteState::Idle;
	}

	const FPDStationMemberView* Local = Members.FindByPredicate([](const FPDStationMemberView& Member) { return Member.bLocal; });
	bLocalReady = Local && Local->bReady;
	bLocalHost = Local && Local->bHost;
	bLocalLeaving = Local && Local->bLeaving;
	LocalExitVoteResponse = Local ? Local->ExitVoteResponse : EPDStationExitVoteResponse::Pending;
	if (State) RefreshRegions(State->GetStationSnapshot());
	RefreshDeparture();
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
	// 지역과 의상은 각각의 화면에서 결과를 표시한다.
	if (Request == TEXT("SelectRegion") || Request == TEXT("Clothing")) return;
	if (Request == TEXT("Start")) bDepartureStartPending = false;
	if ((Request == TEXT("Ready") && !bSuccess) || Request == TEXT("Start")) ResetDeparture();
	bRequestPending = false;
	if (Request == PDStationViewModel::ExitSaveRequest)
	{
		// 종료 저장은 이동을 막지 않는다. 성공도 "저장 중 종료 주의" 경고를 함께 보내므로 기록만 하고,
		// 실패하면 마지막으로 완료된 저장만 남는다고 알린다. 저장 상태 표시는 저장 안내 작업에서 따로 한다.
		UE_LOG(LogPDUI, Log, TEXT("Station exit save %s: %s"), bSuccess ? TEXT("queued") : TEXT("failed"), *Reason);
		NoticeText = bSuccess ? FText::GetEmpty() : ReasonText(Reason, Request);
		OnStationViewChanged.Broadcast();
		return;
	}

	UPDUISubsystem* UI = GetOwningLocalPlayer() ? GetOwningLocalPlayer()->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (bSuccess)
	{
		NoticeText = FText::GetEmpty();
		// 방장의 나가기 성공은 투표 시작이다. 기다리던 Esc 메뉴를 닫고 투표 창이 보이게 한다.
		if (Request == PDStationViewModel::LeaveRequest && bLocalHost && UI)
		{
			UI->NotifyStationExitVoteStarted();
		}
	}
	else
	{
		NoticeText = ReasonText(Reason, Request);
		UE_LOG(LogPDUI, Log, TEXT("Station request %s rejected: %s"), *Request.ToString(), *Reason);

		// 나가기는 Esc 메뉴에서 요청하므로 거절을 그 메뉴에 알려 다시 누를 수 있게 한다.
		if (Request == PDStationViewModel::LeaveRequest)
		{
			bExitRequested = false;
			if (UI)
			{
				UI->NotifyGameExitFailed(NoticeText.ToString());
			}
		}
	}
	RefreshDeparture();
	OnStationViewChanged.Broadcast();
}
