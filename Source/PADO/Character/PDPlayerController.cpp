// Copyright Epic Games, Inc. All Rights Reserved.

#include "PDPlayerController.h"
#include "NPC/Service/PDServiceComponent.h"

#include "PADO.h"
#include "Core/Station/PDStationGameMode.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/PDSessionProfileSubsystem.h"
#include "Character/PDPlayerState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "TimerManager.h"
#include "Engine/GameInstance.h"
#include "Net/UnrealNetwork.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"
#include "Traversal/PDTraversalComponent.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/PDUILog.h"
#include "UI/PDUISubsystem.h"
#include "Settings/PDGameUserSettings.h"

namespace PDPersonalBaseRestore
{
	/** 일반 복원은 한 번만 수행하고 PlayerState·카탈로그 준비가 늦은 경우에만 잠깐 기다립니다. */
	constexpr float RetryIntervalSeconds = 0.1f;
	constexpr int32 MaxInitializationAttempts = 100;
}

APDPlayerController::APDPlayerController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InventoryCommands = CreateDefaultSubobject<UPDInventoryCommandComponent>(TEXT("InventoryCommands"));
	NPCServices = CreateDefaultSubobject<UPDServiceComponent>(TEXT("NPCServices"));
}

void APDPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(APDPlayerController, bSessionProfileReady, COND_OwnerOnly);
}

void APDPlayerController::SetSessionProfileReady(bool bReady)
{
	if (HasAuthority())
	{
		bSessionProfileReady = bReady;
	}
}

void APDPlayerController::Destroyed()
{
	if (HasAuthority() && GetWorld())
	{
		if (APDRaidGameMode* Mode = GetWorld()->GetAuthGameMode<APDRaidGameMode>())
		{
			Mode->NotifyControllerDisconnecting(this);
		}
	}
	Super::Destroyed();
}

FString APDPlayerController::GetSessionProfileParticipantId() const
{
	return ProfileParticipantId;
}

void APDPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
	QueuePersonalBaseProfileRestore();
}

UPDInventoryComponent* APDPlayerController::GetProfileInventory() const
{
	const APDPlayerState* State = GetPlayerState<APDPlayerState>();
	return State ? State->GetInventoryComponent() : nullptr;
}

UPDProfileSubsystem* APDPlayerController::GetLocalProfileSubsystem() const
{
	UGameInstance* Instance = GetGameInstance();
	return Instance && IsLocalController() ? Instance->GetSubsystem<UPDProfileSubsystem>() : nullptr;
}

UPDSessionProfileSubsystem* APDPlayerController::GetServerProfileSubsystem() const
{
	UGameInstance* Instance = GetGameInstance();
	return Instance && HasAuthority() ? Instance->GetSubsystem<UPDSessionProfileSubsystem>() : nullptr;
}

void APDPlayerController::InitializeSessionProfile()
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	APDPlayerState* State = GetPlayerState<APDPlayerState>();
	if (!Profiles || !State)
	{
		return;
	}
	if (ProfileParticipantId.IsEmpty())
	{
		/** 접속자의 ID는 서버 PlayerState에서 구합니다. RPC 인자로 참가자 ID를 받지 않습니다. */
		ProfileParticipantId = State->GetUniqueId().IsValid() ? State->GetUniqueId().ToString()
			: FString::Printf(TEXT("Offline_%s"), *FGuid::NewGuid().ToString());
	}
	if (Profiles->FindProfile(ProfileParticipantId))
	{
		FString Error;
		const bool bReady = LastProfilePlayerState.Get() == State || Profiles->RestoreRuntime(ProfileParticipantId, GetProfileInventory(), Error);
		SetSessionProfileReady(bReady);
		if (bReady)
		{
			LastProfilePlayerState = State;
		}
		UE_LOG(LogPDSession, Display, TEXT("PD.Profile.SessionRestore: Ready=%d Error=%s"), bReady, *Error);
	}
	else
	{
		SetSessionProfileReady(false);
		ClientRequestProfileSubmission(Profiles->GetSessionId());
	}
}

void APDPlayerController::BindProfileCallbacks()
{
	if (UPDProfileSubsystem* Profile = GetLocalProfileSubsystem())
	{
		Profile->OnSaveComplete.AddUniqueDynamic(this, &ThisClass::HandleProfileSaveComplete);
		Profile->OnLoadComplete.AddUniqueDynamic(this, &ThisClass::HandleProfileLoadComplete);
	}
}

void APDPlayerController::UnbindProfileCallbacks()
{
	if (UPDProfileSubsystem* Profile = GetLocalProfileSubsystem())
	{
		Profile->OnSaveComplete.RemoveDynamic(this, &ThisClass::HandleProfileSaveComplete);
		Profile->OnLoadComplete.RemoveDynamic(this, &ThisClass::HandleProfileLoadComplete);
	}
}

void APDPlayerController::RequestSubmitProfile()
{
	if (IsLocalController())
	{
		ServerRequestProfileSubmission();
	}
}

void APDPlayerController::ServerRequestProfileSubmission_Implementation()
{
	if (const UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem())
	{
		ClientRequestProfileSubmission(Profiles->GetSessionId());
	}
}

void APDPlayerController::ClientRequestProfileSubmission_Implementation(FGuid SessionId)
{
	if (ProfileSessionId != SessionId)
	{
		bProfileSubmissionAccepted = false;
	}
	ProfileSessionId = SessionId;
	BindProfileCallbacks();
	UPDProfileSubsystem* Profile = GetLocalProfileSubsystem();
	FString Error;
	if (!Profile || Profile->IsBusy() || Profile->IsDirty() || !Profile->BindSession(SessionId, Error))
	{
		UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Submit: 프로필 로드와 저장을 완료한 뒤 PD.Profile Submit을 사용하세요. %s"), *Error);
		return;
	}
	FPDProfileData Submitted = Profile->GetProfile();
	if (!Submitted.bHasItemSnapshot)
	{
		Submitted.Items = FPDPersonalItemSnapshot();
	}
	if (!UPDSessionProfileSubsystem::IsWithinTransportLimits(Submitted.Items))
	{
		Profile->ReleaseSessionBinding();
		UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Submit: 아이템 전송 한도를 초과했습니다."));
		return;
	}
	ServerSubmitProfile(Submitted);
}

void APDPlayerController::ServerSubmitProfile_Implementation(const FPDProfileData& Submitted)
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	FString Error = TEXT("서버 프로필 또는 전송 상태가 올바르지 않습니다.");
	const bool bSuccess = Profiles && UPDSessionProfileSubsystem::IsWithinTransportLimits(Submitted.Items)
		&& Profiles->RegisterProfile(ProfileParticipantId, Submitted, GetProfileInventory(), Error);
	if (bSuccess)
	{
		SetSessionProfileReady(true);
		LastProfilePlayerState = GetPlayerState<APDPlayerState>();
	}
	ClientProfileSubmissionResult(bSuccess, Error);
}

void APDPlayerController::ClientProfileSubmissionResult_Implementation(bool bSuccess, const FString& Error)
{
	if (bSuccess)
	{
		bProfileSubmissionAccepted = true;
	}
	if (!bSuccess && !bProfileSubmissionAccepted)
	{
		if (UPDProfileSubsystem* Profile = GetLocalProfileSubsystem())
		{
			Profile->ReleaseSessionBinding();
		}
	}
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.SubmitComplete: Success=%d Error=%s"), bSuccess, *Error);
}

void APDPlayerController::HandleProfileLoadComplete(bool bSuccess, const FString& Error)
{
	if (bSuccess && ProfileSessionId.IsValid())
	{
		RequestSubmitProfile();
	}
	else if (bSuccess)
	{
		QueuePersonalBaseProfileRestore();
	}
}

bool APDPlayerController::IsPersonalBaseProfileWorld() const
{
	const UWorld* World = GetWorld();
	const FString BasePackage = GetDefault<UPDGameFlowSettings>()->PersonalBaseMap.ToSoftObjectPath().GetLongPackageName();
	return IsLocalController() && HasAuthority() && World && World->IsGameWorld()
		&& World->GetNetMode() == NM_Standalone && !BasePackage.IsEmpty()
		&& UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) == BasePackage;
}

void APDPlayerController::QueuePersonalBaseProfileRestore()
{
	if (!IsPersonalBaseProfileWorld())
	{
		return;
	}
	BindProfileCallbacks();
	if (!PersonalBaseRestoreTimer.IsValid())
	{
		PersonalBaseRestoreAttempts = 0;
		PersonalBaseRestoreTimer = GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::HandlePersonalBaseProfileRestore);
	}
}

void APDPlayerController::HandlePersonalBaseProfileRestore()
{
	PersonalBaseRestoreTimer.Invalidate();
	if (!IsPersonalBaseProfileWorld())
	{
		return;
	}
	const UPDProfileSubsystem* Profile = GetLocalProfileSubsystem();
	if (!Profile || (!Profile->HasProfile() && !Profile->IsLoadingProfile()))
	{
		/** 슬롯 선택 전에는 물품을 추정하지 않고 이후 로드·최초 저장 완료 이벤트를 기다립니다. */
		return;
	}
	FString Error;
	if (!Profile->IsLoadingProfile() && TryRestorePersonalBaseInventory(Profile->GetProfile(), Error))
	{
		return;
	}
	if (!Error.IsEmpty())
	{
		UE_LOG(LogPDSession, Warning, TEXT("PD.Profile.BaseRestore: Failed Error=%s"), *Error);
		return;
	}
	if (++PersonalBaseRestoreAttempts >= PDPersonalBaseRestore::MaxInitializationAttempts)
	{
		UE_LOG(LogPDSession, Warning, TEXT("PD.Profile.BaseRestore: initialization wait expired. Check PlayerState, inventory and item catalog."));
		return;
	}
	GetWorldTimerManager().SetTimer(PersonalBaseRestoreTimer, this, &ThisClass::HandlePersonalBaseProfileRestore,
		PDPersonalBaseRestore::RetryIntervalSeconds, false);
}

bool APDPlayerController::TryRestorePersonalBaseInventory(const FPDProfileData& Profile, FString& OutError)
{
	OutError.Reset();
	if (!IsPersonalBaseProfileWorld() || !Profile.ProfileId.IsValid() || Profile.ProfileRevision <= 0 || Profile.ActiveRaidId.IsValid())
	{
		OutError = TEXT("개인 거점의 유효한 확정 프로필만 복원할 수 있습니다.");
		return false;
	}
	UPDInventoryComponent* Inventory = GetProfileInventory();
	if (!Inventory || !Inventory->HasBeenInitialized())
	{
		return false;
	}
	if (LastBaseProfileInventory.Get() == Inventory && LastBaseProfileId == Profile.ProfileId
		&& LastBaseProfileRevision == Profile.ProfileRevision)
	{
		return true;
	}
	if (Profile.bHasItemSnapshot)
	{
		const UPDItemCatalog* Catalog = Inventory->GetCatalog();
		if (!Catalog || !Catalog->IsInitialized())
		{
			return false;
		}
		if (!Inventory->ServerApplySnapshot(Profile.Items, OutError))
		{
			return false;
		}
	}
	/** 신규 프로필도 처리한 대상을 기록하되 기본 물품을 빈 스냅샷으로 덮어쓰지 않습니다. */
	LastBaseProfileInventory = Inventory;
	LastBaseProfileId = Profile.ProfileId;
	LastBaseProfileRevision = Profile.ProfileRevision;
	const FPDPersonalItemSnapshot RestoredItems = Inventory->MakeSnapshot();
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.BaseRestore: Applied=%d Revision=%lld Inventory=%d Equipment=%d Stash=%d"),
		Profile.bHasItemSnapshot, Profile.ProfileRevision, RestoredItems.Inventory.Num(),
		RestoredItems.Equipment.Num(), RestoredItems.Stash.Num());
	return true;
}

bool APDPlayerController::CaptureSessionProfile(FString& OutError, const bool bForRaidReturn)
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	if (!Profiles || !IsSessionProfileReady())
	{
		OutError = TEXT("참가자의 서버 프로필 초기화가 필요합니다.");
		return false;
	}
	return bForRaidReturn
		? Profiles->CaptureRuntimeForRaidReturn(ProfileParticipantId, GetProfileInventory(), OutError)
		: Profiles->CaptureRuntime(ProfileParticipantId, GetProfileInventory(), OutError);
}

bool APDPlayerController::TrySaveProfileCheckpoint(FString& OutError, const bool bRaidExtraction, const bool bRaidResult)
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	FPDProfileCheckpoint Checkpoint;
	if (!Profiles || !IsSessionProfileReady())
	{
		OutError = TEXT("참가자의 서버 프로필 초기화가 필요합니다.");
		return false;
	}
	const APDRaidGameMode* RaidMode = GetWorld() ? GetWorld()->GetAuthGameMode<APDRaidGameMode>() : nullptr;
	const bool bCreated = RaidMode && (bRaidExtraction || bRaidResult)
		? Profiles->CreateRaidResultCheckpoint(ProfileParticipantId, GetProfileInventory(), RaidMode->GetRaidId(), Checkpoint, OutError)
		: Profiles->CreateCheckpoint(ProfileParticipantId, GetProfileInventory(), Checkpoint, OutError);
	if (!bCreated)
	{
		return false;
	}
	ClientSaveProfileCheckpoint(Checkpoint, bRaidExtraction);
	return true;
}

bool APDPlayerController::TrySaveRaidStartCheckpoint(const FGuid& RaidId, FString& OutError)
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	FPDProfileCheckpoint Checkpoint;
	if (!Profiles || !IsSessionProfileReady()
		|| !Profiles->CreateRaidStartCheckpoint(ProfileParticipantId, GetProfileInventory(), RaidId, Checkpoint, OutError))
	{
		return false;
	}
	ClientSaveProfileCheckpoint(Checkpoint);
	return true;
}

void APDPlayerController::ClientSaveProfileCheckpoint_Implementation(const FPDProfileCheckpoint& Checkpoint, const bool bRaidExtraction)
{
	if (bRaidExtraction && Checkpoint.SessionId.IsValid() && Checkpoint.ResultId.IsValid() && Checkpoint.SessionId == ProfileSessionId)
	{
		/** 저장 접수·완료와 탈출 성공은 별개입니다. 다른 Actor 채널의 GameState 도착 순서에 의존하지 않습니다. */
		ConfirmedExtractionWorld = GetWorld();
	}
	BindProfileCallbacks();
	if (bIssuingProfileSave || (PendingProfileRequestId != 0
		&& (PendingProfileResultId == Checkpoint.ResultId || !Checkpoint.ResolvedRaidId.IsValid() || Checkpoint.ActiveRaidId.IsValid())))
	{
		/** 중복·일반 결과는 기다리되 최신 레이드 확정 결과는 기존 큐에 추가하고 그 요청만 추적합니다. */
		return;
	}
	UPDProfileSubsystem* Profile = GetLocalProfileSubsystem();
	FString Error;
	if (!Profile || !UPDSessionProfileSubsystem::IsWithinTransportLimits(Checkpoint.Items) || !Profile->CommitCheckpoint(Checkpoint, GetProfileInventory(), Error))
	{
		ServerProfileCheckpointSaved(Checkpoint.ResultId, false, 0, Error.IsEmpty() ? TEXT("로컬 프로필 또는 검증 조건이 준비되지 않았습니다.") : Error);
		return;
	}
	PendingProfileResultId = Checkpoint.ResultId;
	/** 엔진의 즉시 실패 콜백도 반환 ID 설정 뒤에 처리하도록 보관합니다. */
	bIssuingProfileSave = true;
	PendingProfileRequestId = Profile->RequestSave(Error);
	bIssuingProfileSave = false;
	if (ImmediateProfileSaveResult.IsSet())
	{
		const FPDProfileSaveResult Result = ImmediateProfileSaveResult.GetValue();
		ImmediateProfileSaveResult.Reset();
		HandleProfileSaveComplete(Result);
	}
	else if (PendingProfileRequestId == 0)
	{
		ServerProfileCheckpointSaved(PendingProfileResultId, false, 0, Error);
		PendingProfileResultId.Invalidate();
	}
}

void APDPlayerController::HandleProfileSaveComplete(const FPDProfileSaveResult& Result)
{
	/** 거점에 머문 채 새 슬롯을 생성·저장하는 경우도 같은 복원 진입점을 사용합니다. 실패한 최신 캐시도 유지합니다. */
	if (!LastBaseProfileInventory.IsValid())
	{
		QueuePersonalBaseProfileRestore();
	}
	if (bIssuingProfileSave)
	{
		ImmediateProfileSaveResult = Result;
		return;
	}
	if (Result.RequestId != PendingProfileRequestId || PendingProfileRequestId == 0)
	{
		return;
	}
	const FGuid ResultId = PendingProfileResultId;
	PendingProfileRequestId = 0;
	PendingProfileResultId.Invalidate();
	ServerProfileCheckpointSaved(ResultId, Result.bSuccess, Result.ProfileRevision, Result.Error);
}

void APDPlayerController::ServerProfileCheckpointSaved_Implementation(FGuid ResultId, bool bSuccess, int64 ProfileRevision, const FString& Error)
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	const bool bAccepted = Profiles && Profiles->AcknowledgeCheckpoint(ProfileParticipantId, ResultId, bSuccess, ProfileRevision, Error);
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.CheckpointAck: Result=%s Accepted=%d Success=%d Revision=%lld Error=%s"),
		*ResultId.ToString(), bAccepted, bSuccess, ProfileRevision, *Error.Left(256));
	if (bAccepted && !bSuccess)
	{
		if (const APDRaidGameState* Raid = GetWorld()->GetGameState<APDRaidGameState>(); Raid && !Raid->HasMatchStarted())
		{
			ClientStationRequestResult(TEXT("RaidStartSave"), false, TEXT("출격 기록 저장에 실패하여 시작을 보류합니다. 저장 결과를 재시도하거나 나가기를 선택하세요."));
		}
		if (const APDStationGameState* State = GetWorld()->GetGameState<APDStationGameState>(); State && State->IsPlayerExiting(PlayerState))
		{
			ClientStationRequestResult(TEXT("ExitSave"), false, Error.Left(256));
		}
	}
}

void APDPlayerController::RequestRetryProfileCheckpoint()
{
	if (HasAuthority())
	{
		ServerRetryProfileCheckpoint_Implementation();
	}
	else if (IsLocalController())
	{
		ServerRetryProfileCheckpoint();
	}
}

void APDPlayerController::ServerRetryProfileCheckpoint_Implementation()
{
	const UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	const FPDSessionPlayerProfile* Profile = Profiles ? Profiles->FindProfile(ProfileParticipantId) : nullptr;
	if (Profile && Profile->HasUnfinishedCheckpoint())
	{
		ClientSaveProfileCheckpoint(Profile->Checkpoint);
	}
}

void APDPlayerController::BeginPlay()
{
	Super::BeginPlay();

	// 상자·시체·창고를 열면 서버가 알려 온다. 그때 인벤토리 화면을 함께 연다.
	if (IsLocalPlayerController())
	{
		InventoryCommands->OnOpenedContainerChanged.AddDynamic(this, &ThisClass::HandleOpenedContainerChanged);
	}
	QueuePersonalBaseProfileRestore();
}

void APDPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	QueuePersonalBaseProfileRestore();
}

ASpectatorPawn* APDPlayerController::SpawnSpectatorPawn()
{
	if (GetWorld() && GetWorld()->GetGameState<APDRaidGameState>())
	{
		return nullptr;
	}
	return Super::SpawnSpectatorPawn();
}

void APDPlayerController::AutoManageActiveCameraTarget(AActor* SuggestedTarget)
{
	if (IsInState(NAME_Spectating) && GetWorld() && GetWorld()->GetGameState<APDRaidGameState>())
	{
		return;
	}
	Super::AutoManageActiveCameraTarget(SuggestedTarget);
}

void APDPlayerController::RequestSetStationReady(const bool bReady)
{
	if (IsLocalController())
	{
		ServerSetStationReady(bReady);
	}
}

void APDPlayerController::RequestStartStationRaid()
{
	if (IsLocalController())
	{
		ServerStartStationRaid();
	}
}

void APDPlayerController::ServerSetStationReady_Implementation(const bool bReady)
{
	APDStationGameMode* StationMode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
	FString Reason = TEXT("The current world is not a station.");
	const bool bSuccess = StationMode && StationMode->TrySetPlayerReady(this, bReady, Reason);
	ClientStationRequestResult(TEXT("Ready"), bSuccess, Reason);
}

void APDPlayerController::ServerStartStationRaid_Implementation()
{
	APDStationGameMode* StationMode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
	FString Reason = TEXT("The current world is not a station.");
	const bool bSuccess = StationMode && StationMode->TryApproveRaidStart(this, Reason);
	ClientStationRequestResult(TEXT("Start"), bSuccess, Reason);
}

void APDPlayerController::ClientStationRequestResult_Implementation(const FName Request, const bool bSuccess, const FString& Reason)
{
	UE_LOG(LogPDSession, Display, TEXT("Station request %s: %s %s"), *Request.ToString(), bSuccess ? TEXT("Accepted") : TEXT("Rejected"), *Reason);
	OnStationRequestResult.Broadcast(Request, bSuccess, Reason);
}

void APDPlayerController::RequestConfirmStationExchange()
{
	if (IsLocalController())
	{
		ClientStationRequestResult(TEXT("ExchangeComplete"), false, TEXT("교환 완료 체크가 종료 투표로 변경됐습니다. 종료 투표 응답 API를 사용하세요."));
	}
}

void APDPlayerController::RequestRespondStationExitVote(const FGuid VoteId, const bool bAgree)
{
	if (IsLocalController())
	{
		ServerRespondStationExitVote(VoteId, bAgree);
	}
}

void APDPlayerController::RequestCancelStationExitVote(const FGuid VoteId)
{
	if (IsLocalController())
	{
		ServerCancelStationExitVote(VoteId);
	}
}

void APDPlayerController::RequestLeaveStation()
{
	if (IsLocalController())
	{
		ServerLeaveStation();
	}
}

void APDPlayerController::RequestLeaveSession()
{
	if (!IsLocalController())
	{
		return;
	}
	if (GetWorld() && GetWorld()->GetGameState<APDRaidGameState>())
	{
		ServerLeaveRaid();
	}
	else
	{
		RequestLeaveStation();
	}
}

void APDPlayerController::ServerLeaveRaid_Implementation()
{
	APDRaidGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDRaidGameMode>() : nullptr;
	FString Error;
	const bool bSuccess = Mode && Mode->TryLeaveRaid(this, Error);
	ClientStationRequestResult(TEXT("LeaveRaid"), bSuccess, Mode ? Error : TEXT("레이드에서만 요청할 수 있습니다."));
}

void APDPlayerController::ServerRespondStationExitVote_Implementation(const FGuid VoteId, const bool bAgree)
{
	APDStationGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
	FString Error;
	const bool bSuccess = Mode && Mode->TryRespondExitVote(this, VoteId, bAgree, Error);
	ClientStationRequestResult(TEXT("ExitVoteResponse"), bSuccess, Mode ? Error : TEXT("정거장에서만 요청할 수 있습니다."));
}

void APDPlayerController::ServerCancelStationExitVote_Implementation(const FGuid VoteId)
{
	APDStationGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
	FString Error;
	const bool bSuccess = Mode && Mode->TryCancelExitVote(this, VoteId, Error);
	ClientStationRequestResult(TEXT("ExitVoteCancel"), bSuccess, Mode ? Error : TEXT("정거장에서만 요청할 수 있습니다."));
}

void APDPlayerController::ServerLeaveStation_Implementation()
{
	APDStationGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
	FString Error;
	const bool bSuccess = Mode && Mode->TryLeaveStation(this, Error);
	ClientStationRequestResult(TEXT("Leave"), bSuccess, Mode ? Error : TEXT("정거장에서만 요청할 수 있습니다."));
}

void APDPlayerController::ClientReturnToPersonalBase_Implementation(const FPDProfileCheckpoint& FinalCheckpoint, const bool bApplyRaidLoss)
{
	/** 이전 파일 저장이 진행 중이어도 최종 상태를 사본으로 큐에 넣습니다. RPC 완료 응답은 종료 조건이 아닙니다. */
	UPDProfileSubsystem* Profile = GetLocalProfileSubsystem();
	FString Error;
	bool bCommitted = FinalCheckpoint.ResultId.IsValid() && Profile
		&& UPDSessionProfileSubsystem::IsWithinTransportLimits(FinalCheckpoint.Items)
		&& Profile->CommitCheckpoint(FinalCheckpoint, GetProfileInventory(), Error);
	if (!bCommitted && bApplyRaidLoss && Profile)
	{
		/** 손실 승인 후 검증 객체가 사라져도 출격 전 휴대품을 로컬 캐시에 되살리지 않습니다. */
		bCommitted = Profile->CommitDisconnectedRaidLoss(Error);
	}
	else if (!bCommitted && Profile)
	{
		const APDRaidGameState* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
		if (Raid && !Raid->HasMatchStarted())
		{
			/** 시작 전 정상 취소는 검증된 캐시의 물품을 유지하고 미완료 기록만 해제합니다. */
			bCommitted = Profile->CancelRaidBeforeStart(Error);
		}
	}
	if (!bCommitted || Profile->RequestSave(Error, true) == 0)
	{
		ClientStationRequestResult(TEXT("ExitSave"), false,
			Error.IsEmpty() ? TEXT("최종 저장을 요청하지 못했습니다. 마지막 저장 완료 데이터만 복구할 수 있습니다.") : Error);
	}
	else
	{
		ClientStationRequestResult(TEXT("ExitSave"), true, TEXT("저장 중에 게임을 종료하면 최신 데이터가 저장되지 않을 수 있습니다."));
	}
	if (UGameInstance* Instance = GetGameInstance())
	{
		if (UPDGameFlowSubsystem* Flow = Instance->GetSubsystem<UPDGameFlowSubsystem>())
		{
			Flow->BeginApprovedPersonalBaseReturn();
		}
	}
}

void APDPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	if (!IsLocalPlayerController())
	{
		return;
	}

	if (!ensureMsgf(DefaultMappingContext && MoveAction && LookAction && JumpAction && SprintAction && InteractAction && AttackAction && ReloadAction,
		TEXT("PD player input setup is incomplete. Configure every input asset on the PlayerController class defaults.")))
	{
		return;
	}

	UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(InputComponent);
	if (!ensureMsgf(EnhancedInputComponent, TEXT("PADO requires an Enhanced Input component.")))
	{
		return;
	}

	AddDefaultMappingContext();

	EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ThisClass::HandleMove);
	EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &ThisClass::HandleLook);
	EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &ThisClass::HandleJumpStarted);
	EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &ThisClass::HandleJumpCompleted);
	EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Canceled, this, &ThisClass::HandleJumpCompleted);

	// 누르는 동안 유지하는 의도는 Triggered의 값으로 켜고 끝나면 끈다. 눌림·뗌 트리거가
	// 함께 붙은 입력은 뗄 때도 Triggered가 오므로 값을 그대로 넘긴다.
	EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Triggered, this, &ThisClass::HandleSprint);
	EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Completed, this, &ThisClass::HandleSprintCompleted);
	EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Canceled, this, &ThisClass::HandleSprintCompleted);

	EnhancedInputComponent->BindAction(InteractAction, ETriggerEvent::Started, this, &ThisClass::HandleInteract);
    EnhancedInputComponent->BindAction(InteractAction, ETriggerEvent::Completed, this, &ThisClass::HandleInteractReleased);
    EnhancedInputComponent->BindAction(InteractAction, ETriggerEvent::Canceled, this, &ThisClass::HandleInteractReleased);
	EnhancedInputComponent->BindAction(AttackAction, ETriggerEvent::Started, this, &ThisClass::HandleAttackStarted);
	EnhancedInputComponent->BindAction(AttackAction, ETriggerEvent::Completed, this, &ThisClass::HandleAttackCompleted);
	EnhancedInputComponent->BindAction(AttackAction, ETriggerEvent::Canceled, this, &ThisClass::HandleAttackCompleted);
	EnhancedInputComponent->BindAction(ReloadAction, ETriggerEvent::Started, this, &ThisClass::HandleReload);

	// 이하 선택 입력이다. 에셋을 지정하지 않으면 바인딩만 건너뛴다.
	if (GamepadLookAction)
	{
		EnhancedInputComponent->BindAction(GamepadLookAction, ETriggerEvent::Triggered, this, &ThisClass::HandleGamepadLook);
	}

	if (WalkAction)
	{
		EnhancedInputComponent->BindAction(WalkAction, ETriggerEvent::Triggered, this, &ThisClass::HandleWalk);
		EnhancedInputComponent->BindAction(WalkAction, ETriggerEvent::Completed, this, &ThisClass::HandleWalkCompleted);
		EnhancedInputComponent->BindAction(WalkAction, ETriggerEvent::Canceled, this, &ThisClass::HandleWalkCompleted);
	}

	if (CrouchAction)
	{
		// One physical press toggles the native crouch intent. Holding/releasing does not change it.
		EnhancedInputComponent->BindAction(CrouchAction, ETriggerEvent::Started, this, &ThisClass::HandleCrouch);
	}

	if (DropAction)
	{
		EnhancedInputComponent->BindAction(DropAction, ETriggerEvent::Started, this, &ThisClass::HandleDrop);
	}

	if (AimHoldAction)
	{
		// Hold 트리거는 임계 시간을 넘긴 뒤부터 Triggered를 반복한다. 진입은 멱등이다.
		EnhancedInputComponent->BindAction(AimHoldAction, ETriggerEvent::Triggered, this, &ThisClass::HandleAimHoldTriggered);
		EnhancedInputComponent->BindAction(AimHoldAction, ETriggerEvent::Completed, this, &ThisClass::HandleAimHoldCompleted);
		EnhancedInputComponent->BindAction(AimHoldAction, ETriggerEvent::Canceled, this, &ThisClass::HandleAimHoldCompleted);
	}

	if (AimToggleAction)
	{
		EnhancedInputComponent->BindAction(AimToggleAction, ETriggerEvent::Triggered, this, &ThisClass::HandleAimToggle);
	}

	if (EquipmentSlot1Action)
	{
		EnhancedInputComponent->BindAction(EquipmentSlot1Action, ETriggerEvent::Started, this, &ThisClass::HandleEquipmentSlot1);
	}

	if (EquipmentSlot2Action)
	{
		EnhancedInputComponent->BindAction(EquipmentSlot2Action, ETriggerEvent::Started, this, &ThisClass::HandleEquipmentSlot2);
	}

	if (InventoryToggleAction)
	{
		EnhancedInputComponent->BindAction(InventoryToggleAction, ETriggerEvent::Started, this, &ThisClass::HandleInventoryToggle);
	}

	for (int32 Quickslot = 0; Quickslot < QuickslotActions.Num(); ++Quickslot)
	{
		if (QuickslotActions[Quickslot])
		{
			EnhancedInputComponent->BindAction(QuickslotActions[Quickslot], ETriggerEvent::Started, this, &ThisClass::HandleQuickslot, Quickslot);
		}
	}

	if (TeammateUseAction)
	{
		EnhancedInputComponent->BindAction(TeammateUseAction, ETriggerEvent::Started, this, &ThisClass::HandleTeammateUse);
	}

	if (CharacterAbilityAction)
	{
		EnhancedInputComponent->BindAction(CharacterAbilityAction, ETriggerEvent::Started, this, &ThisClass::HandleCharacterAbilityPressed);
		EnhancedInputComponent->BindAction(CharacterAbilityAction, ETriggerEvent::Completed, this, &ThisClass::HandleCharacterAbilityReleased);
		EnhancedInputComponent->BindAction(CharacterAbilityAction, ETriggerEvent::Canceled, this, &ThisClass::HandleCharacterAbilityReleased);
	}
}

void APDPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(PersonalBaseRestoreTimer);
	UnbindProfileCallbacks();
	RemoveDefaultMappingContext();
	Super::EndPlay(EndPlayReason);
}

void APDPlayerController::AddDefaultMappingContext()
{
	if (bDefaultMappingContextAdded || !DefaultMappingContext)
	{
		return;
	}

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!LocalPlayer)
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer))
	{
		Subsystem->AddMappingContext(DefaultMappingContext, DefaultMappingPriority);
		bDefaultMappingContextAdded = true;
	}
}

void APDPlayerController::RemoveDefaultMappingContext()
{
	if (!bDefaultMappingContextAdded || !DefaultMappingContext)
	{
		return;
	}

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!LocalPlayer)
	{
		bDefaultMappingContextAdded = false;
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer))
	{
		Subsystem->RemoveMappingContext(DefaultMappingContext);
	}

	bDefaultMappingContextAdded = false;
}

ATPSCharacterBase* APDPlayerController::GetTPSCharacter() const
{
	return Cast<ATPSCharacterBase>(GetPawn());
}

void APDPlayerController::HandleMove(const FInputActionValue& Value)
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->Move(Value.Get<FVector2D>());
	}
}

void APDPlayerController::HandleLook(const FInputActionValue& Value)
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		FVector2D LookInput = Value.Get<FVector2D>();
		if (const UPDGameUserSettings* Settings = UPDGameUserSettings::Get())
		{
			float Sensitivity = Settings->GetMouseSensitivity();
			const EPDAimState AimState = ControlledCharacter->GetAimState();
			if (AimState == EPDAimState::Shouldered || AimState == EPDAimState::Aiming)
			{
				Sensitivity *= Settings->GetAimSensitivity();
			}
			LookInput *= Sensitivity;
			if (Settings->IsMouseYInverted())
			{
				LookInput.Y = -LookInput.Y;
			}
		}
		ControlledCharacter->Look(LookInput);
	}
}

void APDPlayerController::HandleGamepadLook(const FInputActionValue& Value)
{
	const UWorld* World = GetWorld();
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter(); ControlledCharacter && World)
	{
		ControlledCharacter->Look(Value.Get<FVector2D>() * GamepadLookRate * World->GetDeltaSeconds());
	}
}

void APDPlayerController::HandleJumpStarted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		UPDTraversalComponent* Traversal = ControlledCharacter->FindComponentByClass<UPDTraversalComponent>();
		if (!Traversal || !Traversal->TryTraversalOrConsumeJump()) ControlledCharacter->Jump();
	}
}

void APDPlayerController::HandleJumpCompleted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		if (UPDTraversalComponent* Traversal = ControlledCharacter->FindComponentByClass<UPDTraversalComponent>()) Traversal->ReleaseJump();
		ControlledCharacter->StopJumping();
	}
}

void APDPlayerController::HandleSprint(const FInputActionValue& Value)
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->SetSprintIntent(Value.Get<bool>());
	}
}

void APDPlayerController::HandleSprintCompleted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->SetSprintIntent(false);
	}
}

void APDPlayerController::HandleWalk(const FInputActionValue& Value)
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->SetWalkIntent(Value.Get<bool>());
	}
}

void APDPlayerController::HandleWalkCompleted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->SetWalkIntent(false);
	}
}

void APDPlayerController::HandleCrouch()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		// Intent survives traversal's temporary standing capsule and a blocked uncrouch.
		ControlledCharacter->SetCrouchIntent(!ControlledCharacter->GetTPSMovement()->bWantsToCrouch);
	}
}

void APDPlayerController::HandleInteract()
{
	OnInteractRequested.Broadcast();

	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->Interact();
	}
}

bool APDPlayerController::IsRaidSpectating() const
{
	return IsInState(NAME_Spectating) && GetWorld() && GetWorld()->GetGameState<APDRaidGameState>();
}

void APDPlayerController::HandleAttackStarted()
{
	if (IsRaidSpectating())
	{
		/** 기본 좌클릭은 관전 중 다음 동료 선택으로만 사용합니다. 엔진 RPC는 서버 CanSpectate 검사를 거칩니다. */
		ServerViewNextPlayer();
		return;
	}

	OnAttackRequested.Broadcast();

	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->StartAttacking();
	}
}

void APDPlayerController::HandleAttackCompleted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->StopAttacking();
	}
}

void APDPlayerController::HandleReload()
{
	OnReloadRequested.Broadcast();

	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->ReloadHeldItem();
	}
}

void APDPlayerController::HandleDrop()
{
	OnDropRequested.Broadcast();

	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->DropHeldItem();
	}
}

void APDPlayerController::HandleAimHoldTriggered()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->StartShouldering();
	}
}

void APDPlayerController::HandleAimHoldCompleted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->StopShouldering();
	}
}

void APDPlayerController::HandleAimToggle()
{
	if (IsRaidSpectating())
	{
		/** 기본 우클릭 탭은 관전 중 이전 동료 선택으로만 사용합니다. */
		ServerViewPrevPlayer();
		return;
	}

	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->ToggleAiming();
	}
}

void APDPlayerController::HandleEquipmentSlot1()
{
	InventoryCommands->SelectEquipmentSlot(0);
}

void APDPlayerController::HandleEquipmentSlot2()
{
	InventoryCommands->SelectEquipmentSlot(1);
}

void APDPlayerController::HandleQuickslot(int32 Quickslot)
{
	InventoryCommands->SelectQuickslot(Quickslot);
}

void APDPlayerController::HandleTeammateUse()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->UseHeldItemOnTeammate();
	}
}

void APDPlayerController::HandleCharacterAbilityPressed()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->PressCharacterAbility();
	}
}

void APDPlayerController::HandleCharacterAbilityReleased()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->ReleaseCharacterAbility();
	}
}

void APDPlayerController::HandleInventoryToggle()
{
	if (UCommonActivatableWidget* OpenScreen = InventoryScreen.Get(); OpenScreen && OpenScreen->IsActivated())
	{
		OpenScreen->DeactivateWidget();
		return;
	}

	OpenInventoryScreen();
}

void APDPlayerController::HandleOpenedContainerChanged()
{
	const UCommonActivatableWidget* OpenScreen = InventoryScreen.Get();
	const bool bExternalOpen = InventoryCommands->GetOpenedContainer() || InventoryCommands->IsStashOpen();
	if (bExternalOpen && !(OpenScreen && OpenScreen->IsActivated()))
	{
		OpenInventoryScreen();
	}
}

void APDPlayerController::OpenInventoryScreen()
{
    if (GetTPSCharacter() && !GetTPSCharacter()->IsAlive()) return;
	const TSubclassOf<UPDInventoryScreenWidget> ScreenClass = GetDefault<UPDInventoryUISettings>()->InventoryScreenClass.LoadSynchronous();
	UPDUISubsystem* UISubsystem = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (!ScreenClass || !UISubsystem)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Cannot open the inventory: the screen class is not set (Project Settings > Game > PADO Inventory UI) or the UI subsystem is missing."));
		return;
	}

	// 화면을 열면 진행 중인 시간 행동(재장전, 회복품 사용)은 끝난다.
	InventoryCommands->NotifyInventoryOpened();
	InventoryScreen = UISubsystem->PushWidgetToLayer(EPDUILayer::GameMenu, ScreenClass);
}

void APDPlayerController::HandleInteractReleased()
{
    if (ATPSCharacterBase* Body = GetTPSCharacter())
    {
        Body->GetInteractionComponent()->ReleaseInteract();
    }
}

void APDPlayerController::CloseInventoryForIncapacitation()
{
    if (UCommonActivatableWidget* Screen = InventoryScreen.Get(); Screen && Screen->IsActivated())
    {
        Screen->DeactivateWidget();
    }
}
