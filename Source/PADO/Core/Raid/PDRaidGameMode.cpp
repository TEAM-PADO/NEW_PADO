#include "Core/Raid/PDRaidGameMode.h"

#include "PADO.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Raid/PDRaidExtractionPoint.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Character/PDCharacterBase.h"
#include "Character/PDHealthComponent.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/PDInventoryComponent.h"

namespace PDRaidReturnRules
{
	/** 맵 설정·일시적 이동 실패를 매 프레임 다시 요청하지 않도록 제한합니다. */
	constexpr double ReturnRetryDelaySeconds = 2.0;
}

APDRaidGameMode::APDRaidGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	bUseSeamlessTravel = true;
	GameStateClass = APDRaidGameState::StaticClass();
}

void APDRaidGameMode::BeginPlay()
{
	Super::BeginPlay();
	BindExtractionPoints();
}

void APDRaidGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	PendingExtractionCompletions.Reset();
	UnbindExtractionPoints();
	Super::EndPlay(EndPlayReason);
}

void APDRaidGameMode::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsMatchInProgress())
	{
		EvaluateRaidParticipants();
	}
}

void APDRaidGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (ErrorMessage.IsEmpty())
	{
		ErrorMessage = TEXT("New players cannot join during raid loading or gameplay.");
	}
}

void APDRaidGameMode::PostSeamlessTravel()
{
	Super::PostSeamlessTravel();
	bSeamlessPlayersInitialized = true;
}

void APDRaidGameMode::HandleSeamlessTravelPlayer(AController*& Controller)
{
	Super::HandleSeamlessTravelPlayer(Controller);
	if (APDPlayerController* PlayerController = Cast<APDPlayerController>(Controller); PlayerController && GetGameInstance())
	{
		PlayerController->InitializeSessionProfile();
	}
}

bool APDRaidGameMode::ReadyToStartMatch_Implementation()
{
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APDPlayerController* PlayerController = It->IsValid() ? Cast<APDPlayerController>(It->Get()) : nullptr;
		if (!PlayerController || !PlayerController->IsSessionProfileReady())
		{
			return false;
		}
	}
	/** 실제 도착한 클라이언트만 엔진이 NumPlayers로 옮겨 집계합니다. */
	return GetMatchState() == MatchState::WaitingToStart && bSeamlessPlayersInitialized
		&& NumTravellingPlayers == 0 && NumPlayers > 0;
}

void APDRaidGameMode::HandleMatchHasStarted()
{
	Super::HandleMatchHasStarted();
	/** BeginPlay 이후 생성된 탈출구도 한 번 더 검색하며 AddUnique로 중복 연결을 막습니다. */
	BindExtractionPoints();
	/** 이동 실패 복구로 매치가 재개돼도 이미 확정한 개인 결과와 손실 처리를 초기화하지 않습니다. */
	if (!bRaidResultFinalized)
	{
		InitializeRaidParticipants();
	}
	UE_LOG(LogPDSession, Display, TEXT("Raid: all remaining players loaded. Match started. Players=%d"), NumPlayers);
}

bool APDRaidGameMode::TryReturnPartyToStation(FString& OutError)
{
	OutError.Reset();
	if (!HasAuthority() || !IsMatchInProgress() || bReturnRequested)
	{
		OutError = TEXT("Party return requires an active raid and no pending return.");
		return false;
	}
	UPDGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (!Flow)
	{
		OutError = TEXT("GameFlow is unavailable.");
		return false;
	}
	bReturnRequested = true;
	if (!Flow->TravelPartyToStation(OutError))
	{
		bReturnRequested = false;
		return false;
	}
	ClearRaidSpectatorFlags();
	UE_LOG(LogPDSession, Display, TEXT("Raid: party return approved. File save completion is not required."));
	return true;
}

void APDRaidGameMode::RestoreAfterTravelFailure()
{
	bReturnRequested = false;
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	NextReturnRetryServerTime = (State ? State->GetServerWorldTimeSeconds() : 0.0) + PDRaidReturnRules::ReturnRetryDelaySeconds;
	SetMatchState(MatchState::InProgress);
}

bool APDRaidGameMode::NotifyExtractionEntered(APlayerState* PlayerState, const FName ExtractionId,
	const float DurationSeconds, const double EndServerTime)
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!HasAuthority() || !IsMatchInProgress() || !State || !IsValid(PlayerState)
		|| PlayerState->GetWorld() != GetWorld() || ExtractionId.IsNone() || IsParticipantDead(PlayerState)
		|| !FMath::IsFinite(DurationSeconds) || DurationSeconds <= 0.0f
		|| !FMath::IsFinite(EndServerTime) || EndServerTime <= 0.0)
	{
		return false;
	}

	if (const FPDRaidParticipant* Participant = State->FindRaidParticipant(PlayerState);
		Participant && Participant->State == EPDRaidParticipantState::Extracting)
	{
		/** 중복 BeginOverlap은 같은 탈출구에 한해서만 멱등 성공으로 처리합니다. */
		return Participant->ExtractionId == ExtractionId;
	}

	const bool bStarted = State->BeginExtraction(PlayerState, ExtractionId, DurationSeconds, EndServerTime);
	if (bStarted)
	{
		UE_LOG(LogPDSession, Display, TEXT("Raid extraction started: Player=%s Exit=%s Duration=%.2f End=%.3f"),
			*GetNameSafe(PlayerState), *ExtractionId.ToString(), DurationSeconds, EndServerTime);
	}
	return bStarted;
}

bool APDRaidGameMode::NotifyExtractionExited(APlayerState* PlayerState, const FName ExtractionId)
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!HasAuthority() || !IsMatchInProgress() || !State || !IsValid(PlayerState)
		|| PlayerState->GetWorld() != GetWorld())
	{
		return false;
	}

	const bool bCancelled = State->CancelExtraction(PlayerState, ExtractionId);
	if (bCancelled)
	{
		UE_LOG(LogPDSession, Display, TEXT("Raid extraction cancelled: Player=%s Exit=%s"),
			*GetNameSafe(PlayerState), *ExtractionId.ToString());
	}
	return bCancelled;
}

bool APDRaidGameMode::NotifyExtractionStayCompleted(APlayerState* PlayerState, const FName ExtractionId)
{
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	const FPDRaidParticipant* Participant = State ? State->FindRaidParticipant(PlayerState) : nullptr;
	if (!HasAuthority() || !IsMatchInProgress() || !IsValid(PlayerState)
		|| PlayerState->GetWorld() != GetWorld() || !Participant
		|| Participant->State != EPDRaidParticipantState::Extracting
		|| Participant->ExtractionId != ExtractionId)
	{
		return false;
	}

	if (const FName* PendingExit = PendingExtractionCompletions.Find(PlayerState))
	{
		return *PendingExit == ExtractionId;
	}
	PendingExtractionCompletions.Add(PlayerState, ExtractionId);
	return true;
}

void APDRaidGameMode::BindExtractionPoints()
{
	if (!HasAuthority() || !GetWorld())
	{
		return;
	}

	for (TActorIterator<APDRaidExtractionPoint> It(GetWorld()); It; ++It)
	{
		APDRaidExtractionPoint* ExtractionPoint = *It;
		if (!IsValid(ExtractionPoint) || BoundExtractionPoints.Contains(ExtractionPoint))
		{
			continue;
		}
		ExtractionPoint->OnExtractionStartRequested.AddUniqueDynamic(
			this, &APDRaidGameMode::HandleExtractionStartRequested);
		ExtractionPoint->OnExtractionCancelRequested.AddUniqueDynamic(
			this, &APDRaidGameMode::HandleExtractionCancelRequested);
		ExtractionPoint->OnExtractionStayCompleted.AddUniqueDynamic(
			this, &APDRaidGameMode::HandleExtractionStayCompleted);
		BoundExtractionPoints.Add(ExtractionPoint);
	}
}

void APDRaidGameMode::UnbindExtractionPoints()
{
	for (const TWeakObjectPtr<APDRaidExtractionPoint>& PointPtr : BoundExtractionPoints)
	{
		if (APDRaidExtractionPoint* ExtractionPoint = PointPtr.Get())
		{
			ExtractionPoint->OnExtractionStartRequested.RemoveDynamic(
				this, &APDRaidGameMode::HandleExtractionStartRequested);
			ExtractionPoint->OnExtractionCancelRequested.RemoveDynamic(
				this, &APDRaidGameMode::HandleExtractionCancelRequested);
			ExtractionPoint->OnExtractionStayCompleted.RemoveDynamic(
				this, &APDRaidGameMode::HandleExtractionStayCompleted);
		}
	}
	BoundExtractionPoints.Reset();
}

void APDRaidGameMode::HandleExtractionStartRequested(APlayerController* PlayerController, APawn* Pawn,
	const FName ExtractionId, const float DurationSeconds, const double EndServerTime)
{
	APlayerState* PlayerState = ResolveExtractionPlayerState(PlayerController, Pawn);
	if (!PlayerState || !NotifyExtractionEntered(PlayerState, ExtractionId, DurationSeconds, EndServerTime))
	{
		UE_LOG(LogPDSession, Verbose,
			TEXT("Raid extraction start rejected: Controller=%s Pawn=%s Exit=%s"),
			*GetNameSafe(PlayerController), *GetNameSafe(Pawn), *ExtractionId.ToString());
	}
}

void APDRaidGameMode::HandleExtractionCancelRequested(APlayerController* PlayerController, APawn* Pawn,
	const FName ExtractionId)
{
	/** Pawn 파괴·빙의 해제 중 한쪽만 남아도 확인 가능한 PlayerState로 대기를 정리합니다. */
	APlayerState* PlayerState = IsValid(PlayerController) ? PlayerController->PlayerState : nullptr;
	if (!IsValid(PlayerState) && IsValid(Pawn))
	{
		PlayerState = Pawn->GetPlayerState();
	}
	if (IsValid(PlayerState))
	{
		PendingExtractionCompletions.Remove(PlayerState);
		NotifyExtractionExited(PlayerState, ExtractionId);
	}
}

void APDRaidGameMode::HandleExtractionStayCompleted(APlayerController* PlayerController, APawn* Pawn,
	const FName ExtractionId)
{
	APlayerState* PlayerState = ResolveExtractionPlayerState(PlayerController, Pawn);
	if (!PlayerState || !NotifyExtractionStayCompleted(PlayerState, ExtractionId))
	{
		UE_LOG(LogPDSession, Verbose,
			TEXT("Raid extraction stay completion rejected: Controller=%s Pawn=%s Exit=%s"),
			*GetNameSafe(PlayerController), *GetNameSafe(Pawn), *ExtractionId.ToString());
	}
}

APlayerState* APDRaidGameMode::ResolveExtractionPlayerState(APlayerController* PlayerController, const APawn* Pawn) const
{
	if (!HasAuthority() || !IsValid(PlayerController) || !IsValid(Pawn)
		|| PlayerController->GetWorld() != GetWorld() || Pawn->GetWorld() != GetWorld()
		|| PlayerController->GetPawn() != Pawn || Pawn->GetController() != PlayerController)
	{
		return nullptr;
	}
	return PlayerController->PlayerState;
}

void APDRaidGameMode::InitializeRaidParticipants()
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!State)
	{
		return;
	}

	TArray<APlayerState*> PlayerStates;
	for (APlayerState* PlayerState : State->PlayerArray)
	{
		if (IsValid(PlayerState) && !PlayerState->IsOnlyASpectator())
		{
			PlayerStates.Add(PlayerState);
		}
	}
	State->InitializeRaidParticipants(PlayerStates);
	bRaidResultFinalized = false;
	NextReturnRetryServerTime = 0.0;
}

void APDRaidGameMode::EvaluateRaidParticipants()
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!State)
	{
		return;
	}

	/** 첫 순회에서 사망을 반영하여 같은 프레임에 탈출 시간이 끝나도 실패가 우선합니다. */
	TArray<TObjectPtr<APlayerState>> DeadPlayers;
	for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
	{
		if ((Participant.State == EPDRaidParticipantState::Active
			|| Participant.State == EPDRaidParticipantState::Extracting)
			&& IsParticipantDead(Participant.PlayerState))
		{
			DeadPlayers.Add(Participant.PlayerState);
		}
	}
	for (APlayerState* PlayerState : DeadPlayers)
	{
		PendingExtractionCompletions.Remove(PlayerState);
		if (State->FailParticipant(PlayerState))
		{
			EnterSpectating(PlayerState, false);
			UE_LOG(LogPDSession, Display, TEXT("Raid participant failed by death: Player=%s"), *GetNameSafe(PlayerState));
		}
	}

	/** 전원 기절·사망이면 같은 Tick의 체류 완료보다 실패가 우선합니다. 탈출 완료자는 대상에서 제외합니다. */
	if (IsRemainingPartyWiped(State->GetRaidParticipants()))
	{
		TArray<TObjectPtr<APlayerState>> WipedPlayers;
		for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
		{
			if (Participant.State == EPDRaidParticipantState::Active || Participant.State == EPDRaidParticipantState::Extracting)
			{
				WipedPlayers.Add(Participant.PlayerState);
			}
		}
		for (APlayerState* PlayerState : WipedPlayers)
		{
			PendingExtractionCompletions.Remove(PlayerState);
			if (State->FailParticipant(PlayerState))
			{
				EnterSpectating(PlayerState, false);
			}
		}
		UE_LOG(LogPDSession, Display, TEXT("Raid wipe confirmed: RemainingPlayers=%d"), WipedPlayers.Num());
	}

	/** 탈출구 Timer 완료를 한 Tick 보류해 같은 판정에서 확인된 사망이 항상 우선하도록 합니다. */
	TMap<TWeakObjectPtr<APlayerState>, FName> CompletionRequests = MoveTemp(PendingExtractionCompletions);
	PendingExtractionCompletions.Reset();
	for (const auto& Request : CompletionRequests)
	{
		APlayerState* PlayerState = Request.Key.Get();
		const FPDRaidParticipant* Participant = State->FindRaidParticipant(PlayerState);
		if (Participant && CanApplyStayCompletion(*Participant, Request.Value, IsParticipantDead(PlayerState)))
		{
			CompletePlayerExtraction(PlayerState);
		}
	}

	FinalizeRaidIfResolved();
}

void APDRaidGameMode::CompletePlayerExtraction(APlayerState* PlayerState)
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	APDPlayerController* Controller = PlayerState ? Cast<APDPlayerController>(PlayerState->GetPlayerController()) : nullptr;
	if (!State || !Controller || !State->CompleteExtraction(PlayerState))
	{
		return;
	}

	FString SaveError;
	const bool bSaveRequested = Controller->TrySaveProfileCheckpoint(SaveError);
	if (!bSaveRequested)
	{
		/** 탈출 성공은 취소하지 않습니다. 기획에 따라 저장 실패를 경고하고 종료를 막지 않습니다. */
		UE_LOG(LogPDSession, Error, TEXT("Raid extraction save request failed: Player=%s Error=%s"),
			*GetNameSafe(PlayerState), *SaveError);
	}
	EnterSpectating(PlayerState, true);
	UE_LOG(LogPDSession, Display, TEXT("Raid extraction completed: Player=%s SaveRequested=%d"),
		*GetNameSafe(PlayerState), bSaveRequested);
}

void APDRaidGameMode::FinalizeRaidIfResolved()
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!State || State->GetRaidParticipants().IsEmpty()
		|| HasUnresolvedParticipant(State->GetRaidParticipants()))
	{
		return;
	}

	/** 손실·저장은 한 번만 반영하고 귀환 실패 재시도에서는 결과를 그대로 유지합니다. */
	if (!bRaidResultFinalized)
	{
		bRaidResultFinalized = true;
		for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
		{
			if (Participant.State != EPDRaidParticipantState::Failed)
			{
				continue;
			}
			FString SaveError;
			if (!ApplyFailedParticipantResult(Participant.PlayerState, SaveError))
			{
				UE_LOG(LogPDSession, Error, TEXT("Raid failed-result save request failed: Player=%s Error=%s"),
					*GetNameSafe(Participant.PlayerState), *SaveError);
			}
		}
	}
	if (bReturnRequested || State->GetServerWorldTimeSeconds() < NextReturnRetryServerTime)
	{
		return;
	}

	FString ReturnError;
	if (!TryReturnPartyToStation(ReturnError))
	{
		NextReturnRetryServerTime = State->GetServerWorldTimeSeconds() + PDRaidReturnRules::ReturnRetryDelaySeconds;
		UE_LOG(LogPDSession, Error, TEXT("Raid result finalized but station return failed: %s"), *ReturnError);
	}
}

bool APDRaidGameMode::ApplyFailedParticipantResult(APlayerState* PlayerState, FString& OutError)
{
	APDPlayerState* PDPlayerState = Cast<APDPlayerState>(PlayerState);
	UPDInventoryComponent* Inventory = PDPlayerState ? PDPlayerState->GetInventoryComponent() : nullptr;
	if (!Inventory)
	{
		OutError = TEXT("실패 결과를 반영할 서버 인벤토리가 필요합니다.");
		return false;
	}

	const FPDPersonalItemSnapshot FailedSnapshot = MakeFailedRaidSnapshot(Inventory->MakeSnapshot());
	if (!Inventory->ServerApplySnapshot(FailedSnapshot, OutError))
	{
		return false;
	}

	APDPlayerController* Controller = PlayerState ? Cast<APDPlayerController>(PlayerState->GetPlayerController()) : nullptr;
	if (!Controller)
	{
		/** 연결이 이미 끊겼어도 서버 런타임 손실은 유지하며 로컬 파일 저장만 실패로 보고합니다. */
		OutError = TEXT("실패 결과를 소유 클라이언트에 저장할 플레이어 컨트롤러가 없습니다.");
		return false;
	}
	return Controller->TrySaveProfileCheckpoint(OutError);
}

void APDRaidGameMode::EnterSpectating(APlayerState* PlayerState, const bool bHidePawn)
{
	APlayerController* Controller = PlayerState ? PlayerState->GetPlayerController() : nullptr;
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (!Controller)
	{
		return;
	}

	if (bHidePawn && Pawn)
	{
		/** 추출 몸을 파괴하면 HeldItem EndPlay가 물품을 바닥에 다시 만들 수 있어 월드 수명까지만 숨깁니다. */
		Pawn->SetActorHiddenInGame(true);
		Pawn->SetActorEnableCollision(false);
		Pawn->SetActorTickEnabled(false);
	}
	Controller->StartSpectatingOnly();
}

bool APDRaidGameMode::IsParticipantDead(const APlayerState* PlayerState)
{
	const UPDHealthComponent* Health = GetParticipantHealth(PlayerState);
	return Health && Health->IsDead();
}

const UPDHealthComponent* APDRaidGameMode::GetParticipantHealth(const APlayerState* PlayerState)
{
	const APDCharacterBase* Character = IsValid(PlayerState) ? Cast<APDCharacterBase>(PlayerState->GetPawn()) : nullptr;
	return IsValid(Character) ? Character->GetHealthComponent() : nullptr;
}

bool APDRaidGameMode::IsRemainingPartyWiped(const TArray<FPDRaidParticipant>& Participants)
{
	bool bHasRemainingPlayer = false;
	for (const FPDRaidParticipant& Participant : Participants)
	{
		if (Participant.State != EPDRaidParticipantState::Active && Participant.State != EPDRaidParticipantState::Extracting)
		{
			continue;
		}
		const UPDHealthComponent* Health = GetParticipantHealth(Participant.PlayerState);
		/** 초기화·연결 종료 등으로 생명 상태를 확인할 수 없는 참가자를 사망으로 오인하지 않습니다. */
		if (!Health || (!Health->IsDowned() && !Health->IsDead()))
		{
			return false;
		}
		bHasRemainingPlayer = true;
	}
	return bHasRemainingPlayer;
}

bool APDRaidGameMode::CanApplyStayCompletion(const FPDRaidParticipant& Participant,
	const FName ExtractionId, const bool bDead)
{
	return Participant.State == EPDRaidParticipantState::Extracting && !bDead
		&& !ExtractionId.IsNone() && Participant.ExtractionId == ExtractionId;
}

bool APDRaidGameMode::HasUnresolvedParticipant(const TArray<FPDRaidParticipant>& Participants)
{
	return Participants.ContainsByPredicate([](const FPDRaidParticipant& Participant)
	{
		return Participant.State == EPDRaidParticipantState::Active
			|| Participant.State == EPDRaidParticipantState::Extracting;
	});
}

FPDPersonalItemSnapshot APDRaidGameMode::MakeFailedRaidSnapshot(const FPDPersonalItemSnapshot& CurrentSnapshot)
{
	FPDPersonalItemSnapshot FailedSnapshot = CurrentSnapshot;
	FailedSnapshot.Inventory.Reset();
	FailedSnapshot.Equipment.Reset();
	FailedSnapshot.Quickslots.Reset();
	return FailedSnapshot;
}

void APDRaidGameMode::ClearRaidSpectatorFlags()
{
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!State)
	{
		return;
	}
	for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
	{
		if (IsValid(Participant.PlayerState)
			&& (Participant.State == EPDRaidParticipantState::Extracted
				|| Participant.State == EPDRaidParticipantState::Failed))
		{
			Participant.PlayerState->SetIsSpectator(false);
			Participant.PlayerState->SetIsOnlyASpectator(false);
		}
	}
}
