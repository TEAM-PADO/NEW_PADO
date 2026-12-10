#include "Core/Raid/PDRaidGameMode.h"

#include "PADO.h"
#include "AI/Boss/PDBossCharacterBase.h"
#include "AI/PDAIKillCountSubsystem.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Ending/PDEndingSettings.h"
#include "Core/Raid/PDRaidExtractionPoint.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/PDQuestVisitPoint.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/Struct/PDRaidResultPresentation.h"
#include "Core/Raid/PDLootPlacementComponent.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/PDSessionProfileSubsystem.h"
#include "Character/PDCharacterBase.h"
#include "Character/PDHealthComponent.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameInstance.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "ProfilingDebugging/MiscTrace.h"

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
	LootPlacement = CreateDefaultSubobject<UPDLootPlacementComponent>(TEXT("LootPlacement"));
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
	GetWorldTimerManager().ClearTimer(RaidBossClearTimer);
	for (const TWeakObjectPtr<APDBossCharacterBase>& Boss : RaidBosses)
	{
		if (Boss.IsValid())
		{
			Boss->OnBossDied.RemoveDynamic(this, &ThisClass::HandleRaidBossDied);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void APDRaidGameMode::Tick(const float DeltaSeconds)
{
	/** 준비를 시작한 뒤 프로필 상태가 달라져도 이미 정한 응답 제한 시간은 계속 집계합니다. */
	if (RegionPreparationId.IsValid() && GetMatchState() == MatchState::WaitingToStart && !bHostClosing && ExitCheckpoints.IsEmpty())
	{
		EnsureRegionAssetsReady();
	}
	AdvanceRegionPreparationFailures();
	Super::Tick(DeltaSeconds);
	AdvanceRaidExits();
	if (IsMatchInProgress() && !bHostClosing)
	{
		EvaluateRaidParticipants();
	}
	RefreshRaidSpectatingTargets();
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
	TGuardValue<bool> InitializationGuard(bInitializingSeamlessPlayer, true);
	Super::HandleSeamlessTravelPlayer(Controller);
	if (APDPlayerController* PlayerController = Cast<APDPlayerController>(Controller); PlayerController && GetGameInstance())
	{
		PlayerController->InitializeSessionProfile();
	}
}

bool APDRaidGameMode::ReadyToStartMatch_Implementation()
{
	if (bInitializingSeamlessPlayer || bHostClosing || !ExitCheckpoints.IsEmpty() || GetMatchState() != MatchState::WaitingToStart
		|| !bSeamlessPlayersInitialized || NumTravellingPlayers != 0 || NumPlayers <= 0)
	{
		return false;
	}
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APDPlayerController* PlayerController = It->IsValid() ? Cast<APDPlayerController>(It->Get()) : nullptr;
		if (!PlayerController || !PlayerController->IsSessionProfileReady())
		{
			return false;
		}
	}
	/** 로딩 완료와 실제 파일 저장 완료를 분리합니다. 나가기·종료의 저장 대기 조건으로 사용하지 않습니다. */
	return EnsureRegionAssetsReady() && EnsureRaidStartSaved();
}

bool APDRaidGameMode::EnsureRegionAssetsReady()
{
	UPDGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	const UPDGameFlowSettings* Settings = GetDefault<UPDGameFlowSettings>();
	if (bRegionPreparationServerFailed || !RegionPreparationFailures.IsEmpty()) { return false; }
	if (bRegionAssetsNotRequired) { return true; }
	if (!RegionPreparationId.IsValid())
	{
		FString Error;
		TArray<FSoftObjectPath> Assets;
		if (!Flow || !Settings->ResolveWorldRegion(GetWorld(), Flow->PartyRegionId, PreparingRegionId, Error)
			|| !Settings->ResolveRegionAssets(PreparingRegionId, Assets, Error)
			|| !FMath::IsFinite(Settings->RegionLoadTimeoutSeconds) || Settings->RegionLoadTimeoutSeconds < 1.0f
			|| Settings->RegionLoadTimeoutSeconds > 600.0f)
		{
			QueueRegionPreparationFailure(nullptr, Error.IsEmpty() ? TEXT("지역 로딩 설정이 잘못됐습니다.") : Error, false);
			return false;
		}
		if (Assets.IsEmpty())
		{
			bRegionAssetsNotRequired = true;
			UE_LOG(LogPDSession, Display, TEXT("PD.Region.Gate.NotRequired: Region=%s World=%s Assets=0 (no loader request, preparation RPC or ACK timer)"),
				*PreparingRegionId.ToString(), *GetNameSafe(GetWorld()));
			TRACE_BOOKMARK(TEXT("PD.Region.Gate.NotRequired Region=%s World=%s"), *PreparingRegionId.ToString(), *GetNameSafe(GetWorld()));
			return true;
		}
		RegionPreparationId = FGuid::NewGuid();
		RegionPreparationStartedAt = FPlatformTime::Seconds();
		TRACE_BOOKMARK(TEXT("PD.Region.Gate.Begin Preparation=%s World=%s"), *RegionPreparationId.ToString(), *GetNameSafe(GetWorld()));
		ServerRegionAssetRequestId = Flow->PrepareRegionAssets(GetWorld(), PreparingRegionId);
	}
	bool bServerComplete = false, bServerReady = false;
	FString Error;
	if (!Flow || !Flow->GetRegionAssetPreparation(ServerRegionAssetRequestId, bServerComplete, bServerReady, Error)
		|| (bServerComplete && !bServerReady))
	{
		QueueRegionPreparationFailure(nullptr, Error.IsEmpty() ? TEXT("서버의 지역 자원 준비가 무효화됐습니다.") : Error, false);
		return false;
	}
	TArray<APDPlayerController*> Players;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (APDPlayerController* Player = Cast<APDPlayerController>(It->Get())) { Players.Add(Player); }
	}
	bool bAllReady = bServerComplete && bServerReady && !Players.IsEmpty();
	for (APDPlayerController* Player : Players)
	{
		if (!RegionPreparedPlayers.Contains(Player))
		{
			/** 로컬 Listen Controller의 RPC는 같은 호출 스택에서 응답할 수 있으므로 먼저 명단에 넣습니다. */
			RegionPreparedPlayers.Add(Player, false);
			Player->ClientPrepareRegionAssets(RegionPreparationId, PreparingRegionId);
		}
		if (!RegionPreparedPlayers.FindRef(Player)) { bAllReady = false; }
	}
	if (!RegionPreparationFailures.IsEmpty() || bRegionPreparationServerFailed) { return false; }
	if (!bAllReady && FPlatformTime::Seconds() - RegionPreparationStartedAt >= Settings->RegionLoadTimeoutSeconds)
	{
		if (!bServerReady) { QueueRegionPreparationFailure(nullptr, TEXT("서버의 지역 자원 준비 제한 시간을 초과했습니다."), true); }
		for (APDPlayerController* Player : Players)
		{
			if (!RegionPreparedPlayers.FindRef(Player))
			{
				QueueRegionPreparationFailure(Player, TEXT("클라이언트의 지역 자원 준비 응답 제한 시간을 초과했습니다."), true);
			}
		}
	}
	if (bAllReady && !bRegionPreparationMeasured)
	{
		bRegionPreparationMeasured = true;
		const double ElapsedMs = (FPlatformTime::Seconds() - RegionPreparationStartedAt) * 1000.0;
		UE_LOG(LogPDSession, Display, TEXT("PD.Region.Gate.Ready: Preparation=%s Region=%s Players=%d ElapsedMs=%.3f (assets and ACK only; excludes travel and save)"),
			*RegionPreparationId.ToString(), *PreparingRegionId.ToString(), Players.Num(), ElapsedMs);
		TRACE_BOOKMARK(TEXT("PD.Region.Gate.Ready Preparation=%s ElapsedMs=%.3f"), *RegionPreparationId.ToString(), ElapsedMs);
	}
	return bAllReady;
}

void APDRaidGameMode::NotifyRegionAssetsPrepared(APDPlayerController* Controller, const FGuid PreparationId,
	const bool bSuccess, const FString& Error)
{
	bool* Ready = RegionPreparedPlayers.Find(Controller);
	if (!HasAuthority() || bHostClosing || GetMatchState() != MatchState::WaitingToStart
		|| PreparationId != RegionPreparationId || !PreparationId.IsValid() || !IsValid(Controller)
		|| Controller->GetWorld() != GetWorld() || !Controller->IsSessionProfileReady()
		|| !Ready || *Ready || RegionPreparationFailures.Contains(Controller) || ExitCheckpoints.Contains(Controller)) { return; }
	if (bSuccess) { *Ready = true; }
	else { QueueRegionPreparationFailure(Controller, Error.IsEmpty() ? TEXT("클라이언트의 지역 자원 준비가 실패했습니다.") : Error.Left(512), false); }
}

void APDRaidGameMode::QueueRegionPreparationFailure(APDPlayerController* Controller, const FString& Error, const bool bTimedOut)
{
	if (!Controller)
	{
		bRegionPreparationServerFailed = true;
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			if (APDPlayerController* Player = Cast<APDPlayerController>(It->Get()))
			{
				RegionPreparationFailures.FindOrAdd(Player) = Error.Left(512);
				if (bTimedOut) { RegionPreparationTimeouts.Add(Player); }
			}
		}
	}
	else if (!RegionPreparationFailures.Contains(Controller))
	{
		RegionPreparationFailures.Add(Controller, Error.Left(512));
		if (bTimedOut) { RegionPreparationTimeouts.Add(Controller); }
	}
	UE_LOG(LogPDSession, Warning, TEXT("PD.Region.GateFailed: Player=%s Timeout=%d Error=%s"), *GetNameSafe(Controller), bTimedOut, *Error);
	TRACE_BOOKMARK(TEXT("PD.Region.Gate.Failed Preparation=%s Player=%s Timeout=%d"), *RegionPreparationId.ToString(), *GetNameSafe(Controller), bTimedOut);
}

void APDRaidGameMode::AdvanceRegionPreparationFailures()
{
	if (bHostClosing || GetMatchState() != MatchState::WaitingToStart || RegionPreparationFailures.IsEmpty()) { return; }
	/** 최초 출격 기록 전이므로 정상 로딩 취소의 보존 결과를 기존 이탈 경로로 저장합니다. */
	InitializeRaidParticipants();
	APDPlayerController* Host = nullptr;
	for (const auto& Failure : RegionPreparationFailures)
	{
		if (APDPlayerController* Player = Failure.Key.Get(); Player && Player->IsLocalController()) { Host = Player; break; }
	}
	const bool bCloseAll = bRegionPreparationServerFailed || Host != nullptr;
	TArray<TWeakObjectPtr<APDPlayerController>> FailedPlayers;
	RegionPreparationFailures.GetKeys(FailedPlayers);
	for (const TWeakObjectPtr<APDPlayerController>& PlayerPtr : FailedPlayers)
	{
		APDPlayerController* Player = PlayerPtr.Get();
		if (!Player || ExitCheckpoints.Contains(Player)) { continue; }
		Player->ClientRegionPreparationFailed(RegionPreparationFailures.FindRef(PlayerPtr), RegionPreparationTimeouts.Contains(PlayerPtr));
		if (!bCloseAll)
		{
			FString Error;
			if (!TryLeaveRaid(Player, Error)) { UE_LOG(LogPDSession, Error, TEXT("PD.Region.LeaveFailed: %s"), *Error); }
		}
	}
	if (bCloseAll) { BeginHostRaidExit(Host, true); }
	RegionPreparationFailures.Reset();
	RegionPreparationTimeouts.Reset();
}

bool APDRaidGameMode::EnsureRaidStartSaved()
{
	UPDSessionProfileSubsystem* Profiles = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDSessionProfileSubsystem>() : nullptr;
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!Profiles || !State)
	{
		return false;
	}
	if (!bRaidStartSaveRequested)
	{
		bRaidStartSaveRequested = true;
		RaidId = FGuid::NewGuid();
		InventoryBeforeCorpseLoot.Reset();
		InitializeRaidParticipants();
		State->SetRaidStartPending(RaidId, true);
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			APDPlayerController* Controller = Cast<APDPlayerController>(It->Get());
			FString Error;
			if (!Controller || !Controller->TrySaveRaidStartCheckpoint(RaidId, Error))
			{
				UE_LOG(LogPDSession, Error, TEXT("Raid start record request failed: Player=%s Error=%s"), *GetNameSafe(Controller), *Error);
			}
		}
		UE_LOG(LogPDSession, Display, TEXT("Raid start records requested: Raid=%s. Waiting for each file save ACK."), *RaidId.ToString());
		TRACE_BOOKMARK(TEXT("PD.Raid.StartSave.Requested Raid=%s"), *RaidId.ToString());
	}
	bool bAllSaved = true;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APDPlayerController* Controller = Cast<APDPlayerController>(It->Get());
		const APDPlayerState* Player = Controller ? Controller->GetPlayerState<APDPlayerState>() : nullptr;
		const UPDInventoryComponent* Inventory = Player ? Player->GetInventoryComponent() : nullptr;
		const FString ParticipantId = Controller ? Controller->GetSessionProfileParticipantId() : FString();
		if (!Profiles->IsRaidStartSaved(ParticipantId, Inventory, RaidId))
		{
			bAllSaved = false;
			const FPDSessionPlayerProfile* Profile = Profiles->FindProfile(ParticipantId);
			/** 저장 완료 후 물품 버전이 달라졌으면 실제 출격 상태를 새 사본으로 기록합니다. 미완료 결과는 자동 중복 요청하지 않습니다. */
			if (Controller && Inventory && Profile && Profile->ActiveRaidId == RaidId
				&& Profile->bCheckpointSaved && Profile->CheckpointInventoryRevision != Inventory->GetRevision())
			{
				FString Error;
				if (!Controller->TrySaveRaidStartCheckpoint(RaidId, Error))
				{
					UE_LOG(LogPDSession, Warning, TEXT("Raid start state changed; refresh failed: %s"), *Error);
				}
			}
		}
	}
	return bAllSaved;
}

void APDRaidGameMode::StartMatch()
{
	if (!IsMatchInProgress() && ReadyToStartMatch_Implementation())
	{
		Super::StartMatch();
	}
}

void APDRaidGameMode::HandleMatchHasStarted()
{
	Super::HandleMatchHasStarted();
	if (APDRaidGameState* State = GetGameState<APDRaidGameState>())
	{
		State->SetRaidStartPending(RaidId, false);
	}
	/** BeginPlay 이후 생성된 탈출구도 한 번 더 검색하며 AddUnique로 중복 연결을 막습니다. */
	BindExtractionPoints();
	/** 이동 실패 복구로 매치가 재개돼도 이미 확정한 개인 결과와 손실 처리를 초기화하지 않습니다. */
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	FGuid StartedRaidId;
	int32 StartingPlayerCount = 0;
	if (State && !bRaidResultFinalized && !bHostClosing && !State->TryGetRaidStartInfo(StartedRaidId, StartingPlayerCount))
	{
		InitializeRaidParticipants();
		if (State->ConfirmRaidStart(RaidId, State->GetRaidParticipants().Num()))
		{
			UE_LOG(LogPDSession, Display, TEXT("Raid start confirmed: Raid=%s StartingPlayers=%d"),
				*RaidId.ToString(), State->GetRaidParticipants().Num());
			TRACE_BOOKMARK(TEXT("PD.Raid.Started Raid=%s Players=%d"), *RaidId.ToString(), State->GetRaidParticipants().Num());
		}
	}
	if (State && State->TryGetRaidStartInfo(StartedRaidId, StartingPlayerCount) && RaidStartedServerTime <= 0.0)
	{
		RaidRegionId = PreparingRegionId;
		RaidStartedServerTime = State->GetServerWorldTimeSeconds();
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			if (APDPlayerController* Player = Cast<APDPlayerController>(It->Get()))
			{
				/**
				 * 레이드 PlayerState는 맵 이동 때 새로 만들어져 체력이 기본값(100)이다. 연구·장비 최대 체력 보너스는
				 * 몸이 ASC에 붙을 때 최대 체력만 올리므로, 시작 시점에 늘어난 최대 체력까지 채운다.
				 */
				if (APDPlayerState* PlayerState = Player->GetPlayerState<APDPlayerState>())
				{
					PlayerState->FillHealthToMax();
				}
				Player->ClientClearRaidResultPresentation(StartedRaidId);
				if(auto* Service=Player->FindComponentByClass<UPDServiceComponent>()) Service->BeginQuestRaid(StartedRaidId);
			}
		}
		for(TActorIterator<APDQuestVisitPoint> It(GetWorld());It;++It) It->RefreshPresentPlayers();
		for(TActorIterator<APDRaidExtractionPoint> It(GetWorld());It;++It) It->RefreshQuestVisits();
	}
	InitializeRaidBosses();
	UE_LOG(LogPDSession, Display, TEXT("Raid: all remaining players loaded. Match started. Players=%d"), NumPlayers);
}

void APDRaidGameMode::InitializeRaidBosses()
{
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	FGuid StartedRaidId;
	int32 StartingPlayerCount = 0;
	if (!HasAuthority() || !State || bRaidBossesInitialized || bRaidBossesEnded
		|| bRaidResultFinalized || bHostClosing)
	{
		return;
	}
	if (!State->TryGetRaidStartInfo(StartedRaidId, StartingPlayerCount))
	{
		return;
	}
	bRaidBossesInitialized = true;
	for (TActorIterator<APDBossCharacterBase> It(GetWorld()); It; ++It)
	{
		APDBossCharacterBase* Boss = *It;
		if (!IsValid(Boss))
		{
			continue;
		}
		RaidBosses.Add(Boss);
		if (Boss->EndsRaidOnDeath())
		{
			Boss->OnBossDied.AddUniqueDynamic(this, &ThisClass::HandleRaidBossDied);
		}
		const bool bInitialized = Boss->InitializeForRaid(StartingPlayerCount);
		if (bInitialized)
		{
			UE_LOG(LogPDSession, Display, TEXT("Raid boss initialized: Boss=%s Players=%d"),
				*GetNameSafe(Boss), StartingPlayerCount);
		}
		else
		{
			UE_LOG(LogPDSession, Warning, TEXT("Raid boss initialization rejected: Boss=%s Players=%d. Check boss setup and remove temporary level initialization."),
				*GetNameSafe(Boss), StartingPlayerCount);
		}
	}
}

void APDRaidGameMode::EndRaidBosses()
{
	if (!HasAuthority() || bRaidBossesEnded)
	{
		return;
	}
	bRaidBossesEnded = true;
	FGuid StartedRaidId;
	int32 StartingPlayerCount = 0;
	if (const APDRaidGameState* State = GetGameState<APDRaidGameState>())
	{
		State->TryGetRaidStartInfo(StartedRaidId, StartingPlayerCount);
	}
	for (const TWeakObjectPtr<APDBossCharacterBase>& Boss : RaidBosses)
	{
		if (Boss.IsValid())
		{
			Boss->EndBossRaid();
			UE_LOG(LogPDSession, Display, TEXT("Raid boss ended: Boss=%s StartingPlayers=%d"),
				*GetNameSafe(Boss.Get()), StartingPlayerCount);
		}
	}
}

bool APDRaidGameMode::TryReturnPartyToStation(FString& OutError)
{
	OutError.Reset();
	if (!HasAuthority() || !IsMatchInProgress() || bReturnRequested || bHostClosing || !ExitCheckpoints.IsEmpty())
	{
		OutError = TEXT("Party return requires an active raid and no pending return.");
		return false;
	}
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!State || HasUnresolvedParticipant(State->GetRaidParticipants()))
	{
		OutError = TEXT("미탈출 참가자의 결과를 확정한 뒤 정거장으로 귀환할 수 있습니다.");
		return false;
	}
	if (!bRaidResultFinalized || !AreRaidResultsAcknowledged())
	{
		OutError = TEXT("레이드 결과 확인을 기다리고 있습니다.");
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
	if (!HasAuthority() || !IsMatchInProgress() || bHostClosing || !State || !IsValid(PlayerState)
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
	if (!HasAuthority() || !IsMatchInProgress() || bHostClosing || !IsValid(PlayerState)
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
	AcknowledgedRaidResults.Reset();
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

void APDRaidGameMode::HandleRaidBossDied(APDBossCharacterBase* Boss)
{
	if (!HasAuthority() || !IsValid(Boss) || !Boss->EndsRaidOnDeath() || bRaidBossClearStarted || !CanRunRaidBossClear())
	{
		return;
	}
	bRaidBossClearStarted = true;
	RaidClearBoss = Boss;
	UE_LOG(LogPDSession, Display, TEXT("Raid boss defeated, raid clear pending: Boss=%s"), *GetNameSafe(Boss));
	/** 보통은 체력 0 프레임(HandleRaidBossLethal)에 이미 시작했습니다. 그 알림 없이 온 처치도 같은 결정을 거칩니다. */
	DecideAndStartRaidEnding(Boss);
	/** 사망 Broadcast 직후 보스가 참가자별 퀘스트 처치를 기록하므로, 탈출 확정은 다음 Tick으로 미룹니다. */
	GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::StartRaidBossClear);
}

void APDRaidGameMode::StartRaidBossClear()
{
	if (!CanRunRaidBossClear())
	{
		return;
	}
	BeginRaidBossClear(RaidClearBoss.Get());
}

void APDRaidGameMode::BeginRaidBossClear_Implementation(APDBossCharacterBase* Boss)
{
	// TODO(cinematic): 보스 처치 컷신은 여기서 재생하고, 끝나면 CompleteRaidBossClear()를 호출합니다.
	CompleteRaidBossClear();
}

bool APDRaidGameMode::CanRunRaidBossClear() const
{
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	return HasAuthority() && IsMatchInProgress() && !bHostClosing && !bRaidResultFinalized && !bRaidBossClearCompleted
		&& ExitCheckpoints.IsEmpty() && State && !State->IsRaidClosing();
}

bool APDRaidGameMode::CompleteRaidBossClear()
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!bRaidBossClearStarted || !CanRunRaidBossClear() || !State)
	{
		return false;
	}
	bRaidBossClearCompleted = true;

	/** 사망자는 이번 판정에서 실패로 먼저 확정하고, 살아 있는(기절 포함) 미확정 참가자만 정상 탈출합니다. */
	TArray<TObjectPtr<APlayerState>> Survivors;
	TArray<TObjectPtr<APlayerState>> DeadPlayers;
	for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
	{
		if (Participant.bLeaving || !IsValid(Participant.PlayerState)
			|| (Participant.State != EPDRaidParticipantState::Active && Participant.State != EPDRaidParticipantState::Extracting))
		{
			continue;
		}
		(IsParticipantDead(Participant.PlayerState) ? DeadPlayers : Survivors).Add(Participant.PlayerState);
	}
	for (APlayerState* PlayerState : DeadPlayers)
	{
		PendingExtractionCompletions.Remove(PlayerState);
		if (State->FailParticipant(PlayerState))
		{
			EnterSpectating(PlayerState, false);
		}
	}
	for (APlayerState* PlayerState : Survivors)
	{
		PendingExtractionCompletions.Remove(PlayerState);
		CompletePlayerExtraction(PlayerState, true);
	}
	UE_LOG(LogPDSession, Display, TEXT("Raid cleared by boss defeat: Boss=%s Extracted=%d Failed=%d"),
		*GetNameSafe(RaidClearBoss.Get()), Survivors.Num(), DeadPlayers.Num());
	FinalizeRaidIfResolved();
	return true;
}

void APDRaidGameMode::CompletePlayerExtraction(APlayerState* PlayerState, const bool bRaidBossClear)
{
	static const FName CaveEntryQuest(TEXT("Quest_CarcassCaveEntry"));
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	APDPlayerController* Controller = PlayerState ? Cast<APDPlayerController>(PlayerState->GetPlayerController()) : nullptr;
	const UPDServiceComponent* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
	const bool bCaveEntryInProgress = !bRaidBossClear && Service && Service->IsQuestInProgress(CaveEntryQuest);
	if (!State || !Controller || !State->CompleteExtraction(PlayerState, bRaidBossClear))
	{
		return;
	}
	const bool bPlayExtractionCinematic = bCaveEntryInProgress
		&& Service->GetRuntimeState().GoalCompletedQuests.Contains(CaveEntryQuest);

	FString SaveError;
	/** 관전 빙의 해제 전에 손 무기의 현재 장전 탄도 기존 스냅샷 복원 API로 런타임에 확정합니다. */
	APDPlayerState* Player = Cast<APDPlayerState>(PlayerState);
	UPDInventoryComponent* Inventory = Player ? Player->GetInventoryComponent() : nullptr;
	if (Player) Player->RememberRaidReturnWeapon();
	if (Inventory && !Inventory->ServerApplySnapshot(Inventory->MakeSnapshot(), SaveError))
	{
		UE_LOG(LogPDSession, Error, TEXT("Raid extraction runtime capture failed: Player=%s Error=%s"), *GetNameSafe(PlayerState), *SaveError);
	}
	const FPDPersonalItemSnapshot BeforeResolutionItems = Inventory ? Inventory->MakeSnapshot() : FPDPersonalItemSnapshot();
	const bool bSaveRequested = Controller->TrySaveProfileCheckpoint(SaveError, true);
	if (!bSaveRequested)
	{
		/** 탈출 성공은 취소하지 않습니다. 기획에 따라 저장 실패를 경고하고 종료를 막지 않습니다. */
		UE_LOG(LogPDSession, Error, TEXT("Raid extraction save request failed: Player=%s Error=%s"),
			*GetNameSafe(PlayerState), *SaveError);
	}
	PublishRaidResultPresentation(PlayerState, true, EPDRaidResultEndReason::SafeExtraction, BeforeResolutionItems);
	EnterSpectating(PlayerState, true, bPlayExtractionCinematic);
	UE_LOG(LogPDSession, Display, TEXT("Raid extraction completed: Player=%s SaveRequested=%d"),
		*GetNameSafe(PlayerState), bSaveRequested);
}

void APDRaidGameMode::FinalizeRaidIfResolved()
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (bHostClosing || !ExitCheckpoints.IsEmpty() || !State || State->GetRaidParticipants().IsEmpty()
		|| HasUnresolvedParticipant(State->GetRaidParticipants()))
	{
		return;
	}

	/** 손실·저장은 한 번만 반영하고 귀환 실패 재시도에서는 결과를 그대로 유지합니다. */
	if (!bRaidResultFinalized)
	{
		bRaidResultFinalized = true;
		EndRaidBosses();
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
	const APlayerState* Finisher = State->GetRaidDebriefGate().Finisher.Get();
	const FPDRaidParticipant* Last = IsValid(Finisher) ? State->FindRaidParticipant(Finisher) : nullptr;
	if (!Last || Last->bLeaving || !IsValid(Finisher->GetPlayerController())
		|| Finisher->GetPlayerController()->IsPendingKillPending())
	{
		State->ReleaseRaidDebrief();
	}
	const double Now = State->GetServerWorldTimeSeconds();
	if (ShouldPlayRaidEnding())
	{
		/**
		 * 게임 엔딩은 결과창·결과 확인을 기다리지 않습니다. 엔딩 화면은 보스 체력 0 프레임에 이미 시작했고,
		 * 결과·의뢰 저장은 보스 클리어 확정 때 화면 없이 요청했습니다. 결과가 확정된 뒤에만 메인 메뉴로 보냅니다.
		 */
		if (bReturnRequested)
		{
			return;
		}
		if (!bRaidEndingStarted)
		{
			StartRaidEnding();
		}
		else if (!bRaidEndingFinished && (AreRaidEndingsFinished()
			|| Now - RaidEndingStartedServerTime >= GetDefault<UPDEndingSettings>()->ServerWaitTimeoutSeconds))
		{
			FinishRaidEnding();
		}
		return;
	}
	if (bReturnRequested || Now < NextReturnRetryServerTime || !AreRaidResultsAcknowledged())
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

bool APDRaidGameMode::ShouldPlayRaidEnding() const
{
	return bRaidEndingActive && !bRaidEndingFallbackToStation;
}

bool APDRaidGameMode::CanUseRaidEndingForBoss(const APDBossCharacterBase* Boss, FString& OutReason) const
{
	if (!HasAuthority() || !IsValid(Boss) || !Boss->EndsRaidOnDeath())
	{
		OutReason = TEXT("not a raid-ending boss");
		return false;
	}
	if (!GetDefault<UPDEndingSettings>()->bPlayEndingOnFinalBossClear)
	{
		OutReason = TEXT("ending disabled in settings");
		return false;
	}
	const UPDGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (!Flow)
	{
		OutReason = TEXT("GameFlow is unavailable");
		return false;
	}
	return Flow->ValidateMainMenuReturn(OutReason);
}

bool APDRaidGameMode::WillPlayRaidEndingForBoss(const APDBossCharacterBase* Boss) const
{
	if (bRaidEndingDecided)
	{
		return ShouldPlayRaidEnding() && Boss && Boss == RaidClearBoss.Get();
	}
	FString Reason;
	return !bRaidBossClearStarted && CanRunRaidBossClear() && CanUseRaidEndingForBoss(Boss, Reason);
}

void APDRaidGameMode::HandleRaidBossLethal(APDBossCharacterBase* Boss)
{
	if (!HasAuthority() || !IsValid(Boss) || !Boss->EndsRaidOnDeath() || bRaidBossClearStarted || bRaidEndingDecided
		|| !CanRunRaidBossClear())
	{
		return;
	}
	/** 저장·탈출 확정은 기존처럼 사망 Broadcast(다음 Tick) 뒤에 합니다. 여기서는 화면 전환만 먼저 시작합니다. */
	RaidClearBoss = Boss;
	DecideAndStartRaidEnding(Boss);
}

void APDRaidGameMode::DecideAndStartRaidEnding(const APDBossCharacterBase* Boss)
{
	if (!bRaidEndingDecided)
	{
		bRaidEndingDecided = true;
		FString Reason;
		bRaidEndingActive = CanUseRaidEndingForBoss(Boss, Reason);
		if (bRaidEndingActive)
		{
			UE_LOG(LogPDSession, Display, TEXT("PD.Ending.Server: ending selected for boss clear Boss=%s"), *GetNameSafe(Boss));
		}
		else
		{
			UE_LOG(LogPDSession, Display, TEXT("PD.Ending.Server: ending not used (%s); normal raid result flow Boss=%s"),
				*Reason, *GetNameSafe(Boss));
		}
	}
	if (ShouldPlayRaidEnding())
	{
		StartRaidEnding();
	}
}

void APDRaidGameMode::StartRaidEnding()
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (bRaidEndingStarted || !State)
	{
		return;
	}
	bRaidEndingStarted = true;
	RaidEndingStartedServerTime = State->GetServerWorldTimeSeconds();
	RaidEndingFinishedPlayers.Reset();
	int32 Sent = 0;
	for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
	{
		APDPlayerController* Controller = !Participant.bLeaving && IsValid(Participant.PlayerState)
			? Cast<APDPlayerController>(Participant.PlayerState->GetPlayerController()) : nullptr;
		if (Controller && !Controller->IsPendingKillPending())
		{
			Controller->ClientPlayRaidEnding(RaidId);
			++Sent;
		}
	}
	UE_LOG(LogPDSession, Display, TEXT("PD.Ending.Server: started Raid=%s Players=%d"), *RaidId.ToString(EGuidFormats::Digits), Sent);
}

void APDRaidGameMode::NotifyRaidEndingFinished(APDPlayerController* Controller, const FGuid& EndingRaidId)
{
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	APlayerState* Player = Controller ? Controller->PlayerState.Get() : nullptr;
	if (!HasAuthority() || !bRaidEndingStarted || bRaidEndingFinished || !RaidId.IsValid() || EndingRaidId != RaidId
		|| !Controller || Controller->GetWorld() != GetWorld() || !Player || Player->GetPlayerController() != Controller
		|| !State || !State->FindRaidParticipant(Player))
	{
		return;
	}
	RaidEndingFinishedPlayers.Add(Player);
	UE_LOG(LogPDSession, Display, TEXT("PD.Ending.Server: player finished Player=%s"), *GetNameSafe(Player));
	// 다음 서버 Tick의 FinalizeRaidIfResolved가 전원 종료를 확인하고 메인 메뉴 복귀를 시작합니다.
}

bool APDRaidGameMode::AreRaidEndingsFinished() const
{
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!State)
	{
		return false;
	}
	for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
	{
		APlayerState* Player = Participant.PlayerState;
		if (!Participant.bLeaving && IsValid(Player) && IsValid(Player->GetPlayerController())
			&& !Player->GetPlayerController()->IsPendingKillPending() && !RaidEndingFinishedPlayers.Contains(Player))
		{
			return false;
		}
	}
	return true;
}

void APDRaidGameMode::FinishRaidEnding()
{
	if (bRaidEndingFinished || bHostClosing)
	{
		return;
	}
	bRaidEndingFinished = true;
	FString Error;
	const UPDGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (!Flow || !Flow->ValidateMainMenuReturn(Error))
	{
		/** 메인 메뉴로 갈 수 없으면 결과를 잃지 않도록 기존 정거장 귀환을 다음 Tick에 사용합니다. */
		bRaidEndingFallbackToStation = true;
		/** 엔딩에서는 결과창을 띄우지 않아 확인을 받지 못했습니다. 정거장 귀환이 결과 확인 대기에 막히지 않게 전원 확인으로 둡니다. */
		if (APDRaidGameState* State = GetGameState<APDRaidGameState>())
		{
			for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
			{
				if (IsValid(Participant.PlayerState))
				{
					AcknowledgedRaidResults.Add(Participant.PlayerState.Get());
				}
			}
			State->ReleaseRaidDebrief();
		}
		UE_LOG(LogPDSession, Error, TEXT("PD.Ending.Server: main menu return unavailable, falling back to station: %s"), *Error);
		return;
	}
	APlayerController* Host = nullptr;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* Candidate = It->Get(); Candidate && Candidate->IsLocalController())
		{
			Host = Candidate;
			break;
		}
	}
	UE_LOG(LogPDSession, Display, TEXT("PD.Ending.Server: returning party to main menu Finished=%d Host=%s"),
		RaidEndingFinishedPlayers.Num(), *GetNameSafe(Host));
	BeginHostRaidExit(Host, true);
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

	const FPDPersonalItemSnapshot BeforeResolutionItems = Inventory->MakeSnapshot();
	const FPDPersonalItemSnapshot FailedSnapshot = UPDProfileSubsystem::MakeFailedRaidSnapshot(BeforeResolutionItems);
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
	const bool bSaved = Controller->TrySaveProfileCheckpoint(OutError, false, true);
	PublishRaidResultPresentation(PlayerState, false, EPDRaidResultEndReason::Death, BeforeResolutionItems);
	return bSaved;
}

void APDRaidGameMode::PublishRaidResultPresentation(APlayerState* PlayerState, const bool bExtracted,
	const EPDRaidResultEndReason EndReason, const FPDPersonalItemSnapshot& BeforeResolutionItems)
{
	/** 게임 엔딩에서는 결과 화면 자료를 보내지 않습니다. 저장은 별도 경로(TrySaveProfileCheckpoint 등)로 이미 요청됩니다. */
	if (ShouldPlayRaidEnding())
	{
		return;
	}
	APDPlayerController* Controller = PlayerState ? Cast<APDPlayerController>(PlayerState->GetPlayerController()) : nullptr;
	const APDPlayerState* Player = Cast<APDPlayerState>(PlayerState);
	const UPDInventoryComponent* Inventory = Player ? Player->GetInventoryComponent() : nullptr;
	FPDRaidResultPresentation Result;
	if (!Controller || !Inventory || !BuildRaidResultPresentation(PlayerState, bExtracted, EndReason,
		BeforeResolutionItems, Inventory->MakeSnapshot(), Result))
	{
		return;
	}
	UE_LOG(LogPDSession, Display,
		TEXT("PD.Raid.ResultPresentation.Server: Raid=%s Player=%s Extracted=%d EndReason=%s PartyResolved=%d Acquired=%d Final=%d Lost=%d HasKillCount=%d KillCount=%d"),
		*Result.RaidId.ToString(EGuidFormats::Digits), *GetNameSafe(PlayerState), Result.bExtracted,
		PDRaidResultPresentation::ToLogString(Result.EndReason), Result.bPartyResolved,
		Result.AcquiredItemCount, Result.FinalItemCount, Result.LostItemCount, Result.bHasKillCount, Result.KillCount);
	Controller->ClientReceiveRaidResultPresentation(Result);
}

void APDRaidGameMode::RememberInventoryBeforeCorpseLoot(const UPDInventoryComponent& Inventory)
{
	APlayerState* PlayerState = Cast<APlayerState>(Inventory.GetOwner());
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	const FPDRaidParticipant* Participant = PlayerState && State ? State->FindRaidParticipant(PlayerState) : nullptr;
	if (HasAuthority() && IsMatchInProgress() && RaidId.IsValid() && Participant && Participant->IsUnresolved()
		&& !InventoryBeforeCorpseLoot.Contains(PlayerState))
	{
		InventoryBeforeCorpseLoot.Add(PlayerState, Inventory.MakeSnapshot());
	}
}

bool APDRaidGameMode::BuildRaidResultPresentation(APlayerState* PlayerState, const bool bExtracted,
	const EPDRaidResultEndReason EndReason, const FPDPersonalItemSnapshot& Before,
	const FPDPersonalItemSnapshot& Final, FPDRaidResultPresentation& Result) const
{
	const APDPlayerController* Controller = PlayerState ? Cast<APDPlayerController>(PlayerState->GetPlayerController()) : nullptr;
	UPDSessionProfileSubsystem* Profiles = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDSessionProfileSubsystem>() : nullptr;
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	const FPDRaidParticipant* Participant = State ? State->FindRaidParticipant(PlayerState) : nullptr;
	if (!Controller || !Profiles || !Participant || !RaidId.IsValid())
	{
		return false;
	}
	FString Error;
	const bool bPartyResolved = !HasUnresolvedParticipant(State->GetRaidParticipants());
	const FPDPersonalItemSnapshot* BeforeDeath = bExtracted ? nullptr : InventoryBeforeCorpseLoot.Find(PlayerState);
	if (!Profiles->BuildRaidResultPresentation(Controller->GetSessionProfileParticipantId(), RaidId, RaidRegionId,
		bExtracted, bPartyResolved, EndReason, RaidStartedServerTime, Participant->ResolvedAtServerTime,
		BeforeDeath ? *BeforeDeath : Before, Final, Result, Error))
	{
		UE_LOG(LogPDSession, Warning, TEXT("Raid result presentation unavailable: Player=%s Error=%s"),
			*GetNameSafe(PlayerState), *Error);
		return false;
	}
	FGuid StartedRaidId;
	int32 StartingPlayerCount = 0;
	const UPDAIKillCountSubsystem* KillCounts = GetWorld()->GetSubsystem<UPDAIKillCountSubsystem>();
	if (KillCounts && KillCounts->IsTrackingKills()
		&& State->TryGetRaidStartInfo(StartedRaidId, StartingPlayerCount) && StartedRaidId == Result.RaidId)
	{
		Result.KillCount = KillCounts->GetKillCount(PlayerState);
		Result.bHasKillCount = true;
	}
	return true;
}

void APDRaidGameMode::AcknowledgeRaidResult(APDPlayerController* Controller, const FGuid& ResultRaidId)
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	APlayerState* Player = Controller ? Controller->PlayerState.Get() : nullptr;
	const FPDRaidParticipant* Participant = State ? State->FindRaidParticipant(Player) : nullptr;
	if (!HasAuthority() || !IsMatchInProgress() || bHostClosing || bReturnRequested
		|| !RaidId.IsValid() || ResultRaidId != RaidId || !Controller || Controller->GetWorld() != GetWorld()
		|| !Player || Player->GetPlayerController() != Controller || !Participant || Participant->bLeaving
		|| Participant->IsUnresolved() || HasUnresolvedParticipant(State->GetRaidParticipants())) return;
	const FPDRaidDebriefGate& Gate = State->GetRaidDebriefGate();
	if (!Gate.bReleased && Gate.Finisher != Player) return;
	AcknowledgedRaidResults.Add(Player);
	State->ReleaseRaidDebrief();
	UE_LOG(LogPDSession, Display, TEXT("Raid result acknowledged: Raid=%s Player=%s"),
		*RaidId.ToString(EGuidFormats::Digits), *GetNameSafe(Player));
	// The next normal server tick performs the existing finalization/return once everyone is ready.
}

bool APDRaidGameMode::AreRaidResultsAcknowledged() const
{
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!State || !State->GetRaidDebriefGate().bReleased || State->GetRaidParticipants().IsEmpty()
		|| HasUnresolvedParticipant(State->GetRaidParticipants())) return false;
	for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
	{
		APlayerState* Player = Participant.PlayerState;
		// Disconnect and explicit-leave cleanup must not leave the party waiting for an absent owner.
		if (!Participant.bLeaving && IsValid(Player) && IsValid(Player->GetPlayerController())
			&& !Player->GetPlayerController()->IsPendingKillPending() && !AcknowledgedRaidResults.Contains(Player)) return false;
	}
	return true;
}

void APDRaidGameMode::EnterSpectating(APlayerState* PlayerState, const bool bHidePawn, const bool bPlayExtractionCinematic)
{
	APlayerController* Controller = PlayerState ? PlayerState->GetPlayerController() : nullptr;
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (!Controller)
	{
		return;
	}

	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	APDPlayerController* Player = Cast<APDPlayerController>(Controller);
	const bool bLast = State && !HasUnresolvedParticipant(State->GetRaidParticipants());
	if (bLast && Player && State->FindRaidParticipant(PlayerState))
	{
		State->SetRaidDebriefFinisher(PlayerState);
	}
	const auto NotifyResult = [&]
	{
		if (const FPDRaidParticipant* Participant = State ? State->FindRaidParticipant(PlayerState) : nullptr; Player && Participant)
		{
			const bool bExtracted = Participant->State == EPDRaidParticipantState::Extracted;
			if (!bExtracted && !bLast)
			{
				const APDPlayerState* PDState = Cast<APDPlayerState>(PlayerState);
				if (const UPDInventoryComponent* Inventory = PDState ? PDState->GetInventoryComponent() : nullptr)
				{
					const FPDPersonalItemSnapshot Before = Inventory->MakeSnapshot();
					FPDRaidResultPresentation Preview;
					if (BuildRaidResultPresentation(PlayerState, false, EPDRaidResultEndReason::Death,
						Before, UPDProfileSubsystem::MakeFailedRaidSnapshot(Before), Preview))
					{
						// Preview only. Actual loss and save remain in party finalization.
						Preview.FinalItems.Reset();
						Preview.ReturnedItems.Reset();
						Preview.AcquiredItems.Reset();
						Preview.LostItems.Reset();
						Player->ClientReceiveRaidOutcomePreview(Preview);
					}
				}
			}
			Player->ClientNotifyRaidResult(bExtracted, bLast, bPlayExtractionCinematic);
		}
	};
	/** 게임 엔딩 중에는 결과 알림·결과 미리보기를 보내지 않습니다. 몸 숨김·관전 전환은 그대로 합니다. */
	const bool bNotifyResult = !ShouldPlayRaidEnding();
	if (bNotifyResult && !bPlayExtractionCinematic) NotifyResult();

	if (bHidePawn && Pawn)
	{
		/** 추출 몸을 파괴하면 HeldItem EndPlay가 물품을 바닥에 다시 만들 수 있어 월드 수명까지만 숨깁니다. */
		/** 달리던 속도가 다른 화면에 남아 발소리가 이어지지 않게 먼저 멈춥니다. */
		if (const ACharacter* Character = Cast<ACharacter>(Pawn))
		{
			if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
			{
				Movement->StopMovementImmediately();
				Movement->DisableMovement();
			}
		}
		Pawn->SetActorHiddenInGame(true);
		Pawn->SetActorTickEnabled(false);
		Pawn->ForceNetUpdate();
		/**
		 * 숨김과 충돌 끄기를 같은 틱에 하면 엔진 relevancy가 곧바로 이 몸을 빼서 숨김·정지가 다른 클라이언트에
		 * 전달되지 않습니다. 숨김이 복제될 시간을 둔 뒤 충돌을 끕니다.
		 */
		FTimerHandle CollisionHandle;
		GetWorldTimerManager().SetTimer(CollisionHandle, FTimerDelegate::CreateWeakLambda(Pawn, [Pawn]
		{
			Pawn->SetActorEnableCollision(false);
		}), ExtractedBodyCollisionDelay, false);
	}
	if (Pawn)
	{
		SpectatingBodies.Add(PlayerState, Pawn);
	}
	Controller->StartSpectatingOnly();
	/** StartSpectatingOnly는 서버 상태만 바꾸므로 소유 클라이언트에도 엔진 상태 전환을 명시합니다. */
	Controller->ClientGotoState(NAME_Spectating);
	RefreshRaidSpectatingTargets();
	// Apply the initial spectator camera before Sequencer takes over the local view.
	if (bNotifyResult && bPlayExtractionCinematic) NotifyResult();
}

APawn* APDRaidGameMode::GetSpectatingBody(APlayerState* PlayerState) const
{
	return SpectatingBodies.FindRef(PlayerState).Get();
}

bool APDRaidGameMode::CanSpectate_Implementation(APlayerController* Viewer, APlayerState* ViewTarget)
{
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!HasAuthority() || !State || State->IsRaidClosing() || bHostClosing || bReturnRequested
		|| !IsValid(Viewer) || Viewer->IsPendingKillPending() || Viewer->GetWorld() != GetWorld() || !IsValid(ViewTarget)
		|| Viewer->PlayerState == ViewTarget)
	{
		return false;
	}
	const FPDRaidParticipant* Observer = State->FindRaidParticipant(Viewer->PlayerState);
	const FPDRaidParticipant* Target = State->FindRaidParticipant(ViewTarget);
	if (!Observer || Observer->bLeaving
		|| (Observer->State != EPDRaidParticipantState::Extracted && Observer->State != EPDRaidParticipantState::Failed)
		|| !Target || Target->bLeaving
		|| (Target->State != EPDRaidParticipantState::Active && Target->State != EPDRaidParticipantState::Extracting))
	{
		return false;
	}
	const APawn* Pawn = ViewTarget->GetPawn();
	const APlayerController* TargetController = ViewTarget->GetPlayerController();
	const UPDHealthComponent* Health = GetParticipantHealth(ViewTarget);
	/** 전원 기절 판정과 별개로 실제 조작 가능한 동료를 우선 관전합니다. */
	return IsValid(Pawn) && !Pawn->IsActorBeingDestroyed() && !Pawn->IsHidden()
		&& Pawn->GetWorld() == GetWorld() && IsValid(TargetController) && TargetController->GetPawn() == Pawn
		&& !TargetController->IsPendingKillPending() && Health && Health->IsAlive();
}

void APDRaidGameMode::RefreshRaidSpectatingTargets()
{
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!HasAuthority() || !State || bHostClosing || bReturnRequested || State->IsRaidClosing())
	{
		return;
	}
	for (const FPDRaidParticipant& Participant : State->GetRaidParticipants())
	{
		APlayerController* Viewer = IsValid(Participant.PlayerState) ? Participant.PlayerState->GetPlayerController() : nullptr;
		if (!IsValid(Viewer) || Viewer->IsPendingKillPending() || Participant.bLeaving || !Viewer->IsInState(NAME_Spectating)
			|| (Participant.State != EPDRaidParticipantState::Extracted && Participant.State != EPDRaidParticipantState::Failed))
		{
			continue;
		}
		if (const APDPlayerController* Player = Cast<APDPlayerController>(Viewer); Player && Player->IsPlayingRaidExtractionCinematic())
		{
			continue;
		}
		APawn* Current = Viewer->PlayerCameraManager ? Viewer->PlayerCameraManager->GetViewTargetPawn() : nullptr;
		if (Current && CanSpectate_Implementation(Viewer, Current->GetPlayerState()))
		{
			continue;
		}
		APawn* Next = nullptr;
		for (const FPDRaidParticipant& Candidate : State->GetRaidParticipants())
		{
			if (CanSpectate_Implementation(Viewer, Candidate.PlayerState))
			{
				Next = Candidate.PlayerState->GetPawn();
				break;
			}
		}
		AActor* Target = Next ? static_cast<AActor*>(Next) : Viewer;
		if (Viewer->GetViewTarget() != Target)
		{
			if (!Next && !HasUnresolvedParticipant(State->GetRaidParticipants()))
			{
				if (APDPlayerController* Player = Cast<APDPlayerController>(Viewer)) Player->ClientHoldRaidSpectatorView();
			}
			/** 서버 SetViewTarget이 기존 ClientSetViewTarget과 TargetViewRotation 복제를 사용합니다. */
			Viewer->SetViewTarget(Target);
			UE_LOG(LogPDSession, Display, TEXT("PD.Raid.Spectating: Viewer=%s Target=%s"),
				*GetNameSafe(Participant.PlayerState), *GetNameSafe(Next ? Next->GetPlayerState() : nullptr));
		}
	}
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
	return Participant.State == EPDRaidParticipantState::Extracting && !Participant.bLeaving && !bDead
		&& !ExtractionId.IsNone() && Participant.ExtractionId == ExtractionId;
}

bool APDRaidGameMode::HasUnresolvedParticipant(const TArray<FPDRaidParticipant>& Participants)
{
	return Participants.ContainsByPredicate([](const FPDRaidParticipant& Participant)
	{
		return Participant.IsUnresolved();
	});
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

bool APDRaidGameMode::TryLeaveRaid(APlayerController* Requester, FString& OutError)
{
	OutError.Reset();
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!HasAuthority() || !IsValid(Requester) || Requester->GetWorld() != GetWorld()
		|| !State || !State->PlayerArray.Contains(Requester->PlayerState)
		|| (!IsMatchInProgress() && GetMatchState() != MatchState::WaitingToStart) || bReturnRequested)
	{
		OutError = TEXT("진행 중인 본인 레이드에서만 나가기를 요청할 수 있습니다.");
		return false;
	}
	if (!State->FindRaidParticipant(Requester->PlayerState))
	{
		/** 최초 기록 요청 전의 로딩 중 나가기도 현재 도착한 참가자 명단으로 처리합니다. */
		InitializeRaidParticipants();
	}
	/** 최종 RPC나 OSS 정리 실패 시 같은 결과로 재시도하며 손실을 다시 판정하지 않습니다. */
	if (const FPDProfileCheckpoint* Existing = ExitCheckpoints.Find(Requester))
	{
		if (ReturnIssued.Contains(Requester))
		{
			CastChecked<APDPlayerController>(Requester)->ClientReturnToMainMenu(*Existing,
				IsMatchInProgress() && State->FindRaidParticipant(Requester->PlayerState)->State != EPDRaidParticipantState::Extracted);
		}
		return true;
	}
	UPDGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (!Cast<APDPlayerController>(Requester) || !Flow || !Flow->ValidateMainMenuReturn(OutError))
	{
		if (OutError.IsEmpty())
		{
			OutError = TEXT("코어 Controller와 유효한 메인 메뉴 설정이 필요합니다.");
		}
		return false;
	}
	if (Requester->IsLocalController())
	{
		BeginHostRaidExit(Requester, true);
	}
	else
	{
		QueueRaidExit(Requester);
	}
	UE_LOG(LogPDSession, Display, TEXT("Raid leave approved: Player=%s WholeParty=%d"), *Requester->GetName(), bHostClosing);
	return true;
}

void APDRaidGameMode::BeginHostRaidExit(APlayerController* Host, const bool bIncludeHost)
{
	bHostClosing = true;
	EndRaidBosses();
	ClosingHost = Host;
	if (APDRaidGameState* State = GetGameState<APDRaidGameState>())
	{
		State->BeginRaidClosing();
	}
	PendingExtractionCompletions.Reset();
	/** Pawn 파괴가 Controller 순회에 영향을 주지 않도록 대상 사본을 구성합니다. */
	TArray<APlayerController*> Controllers;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (APDPlayerController* Target = Cast<APDPlayerController>(It->Get()); Target && (bIncludeHost || Target != Host))
		{
			Controllers.Add(Target);
		}
	}
	for (APlayerController* Target : Controllers)
	{
		QueueRaidExit(Target);
	}
}

void APDRaidGameMode::PrepareDepartingPlayer(APlayerController* Controller, const EPDRaidResultEndReason EndReason)
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	APlayerState* PlayerState = Controller ? Controller->PlayerState.Get() : nullptr;
	const FPDRaidParticipant* Participant = State ? State->FindRaidParticipant(PlayerState) : nullptr;
	if (!Participant || Participant->bLeaving)
	{
		return;
	}
	const bool bFailed = IsMatchInProgress() && Participant->State != EPDRaidParticipantState::Extracted;
	PendingExtractionCompletions.Remove(PlayerState);
	State->FailParticipant(PlayerState);
	State->MarkParticipantLeaving(PlayerState);
	if (bFailed)
	{
		APDPlayerState* Player = Cast<APDPlayerState>(PlayerState);
		UPDInventoryComponent* Inventory = Player ? Player->GetInventoryComponent() : nullptr;
		FString Error;
		const FPDPersonalItemSnapshot BeforeResolutionItems = Inventory ? Inventory->MakeSnapshot() : FPDPersonalItemSnapshot();
		if (!Inventory || !Inventory->ServerApplySnapshot(UPDProfileSubsystem::MakeFailedRaidSnapshot(BeforeResolutionItems), Error))
		{
			UE_LOG(LogPDSession, Error, TEXT("Raid leave loss application failed: Player=%s Error=%s"), *GetNameSafe(PlayerState), *Error);
		}
		else
		{
			/** 이탈 요청·호스트 종료·단절은 같은 실패 스냅샷을 쓰므로, 결과 사유만 연결 종료로 구분합니다. */
			PublishRaidResultPresentation(PlayerState, false, EndReason, BeforeResolutionItems);
		}
	}
	UE_LOG(LogPDSession, Display, TEXT("Raid departure result: Player=%s Failed=%d"), *GetNameSafe(PlayerState), bFailed);
}

void APDRaidGameMode::RemoveDepartingBody(APlayerController* Controller)
{
	if (!Controller)
	{
		return;
	}
	APlayerState* PlayerState = Controller->PlayerState;
	/** 관전자의 이전 몸과 현재 빙의 몸을 모두 정리합니다. 사망 API를 호출해 시체를 만들지 않습니다. */
	APawn* CurrentPawn = Controller->GetPawn();
	APawn* PreviousPawn = SpectatingBodies.FindRef(PlayerState).Get();
	DestroyDepartingPawn(CurrentPawn);
	if (PreviousPawn != CurrentPawn)
	{
		DestroyDepartingPawn(PreviousPawn);
	}
	SpectatingBodies.Remove(PlayerState);
}

void APDRaidGameMode::DestroyDepartingPawn(APawn* Pawn)
{
	if (!IsValid(Pawn))
	{
		return;
	}
	if (APDCharacterBase* Character = Cast<APDCharacterBase>(Pawn))
	{
		if (UPDHeldItemComponent* Hand = Character->GetHeldItemComponent())
		{
			/** 일반 손 물품도 장비 스냅샷 밖에 존재할 수 있으므로 반드시 먼저 파괴합니다. */
			Hand->DestroyHeldItem();
		}
	}
	Pawn->Destroy();
}

void APDRaidGameMode::QueueRaidExit(APlayerController* Controller)
{
	APDPlayerController* Target = Cast<APDPlayerController>(Controller);
	if (!Target || ExitCheckpoints.Contains(Target))
	{
		return;
	}
	PrepareDepartingPlayer(Target);
	FPDProfileCheckpoint& Checkpoint = ExitCheckpoints.Add(Target);
	UPDSessionProfileSubsystem* Profiles = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDSessionProfileSubsystem>() : nullptr;
	const APDPlayerState* Player = Target->GetPlayerState<APDPlayerState>();
	FString Error;
	const FPDSessionPlayerProfile* Cached = Profiles ? Profiles->FindProfile(Target->GetSessionProfileParticipantId()) : nullptr;
	const bool bResolveRaid = RaidId.IsValid() && Cached && (Cached->ActiveRaidId == RaidId || Cached->ResolvedRaidId == RaidId);
	const bool bCreated = Profiles && Player && (bResolveRaid
		? Profiles->CreateRaidResultCheckpoint(Target->GetSessionProfileParticipantId(), Player->GetInventoryComponent(), RaidId, Checkpoint, Error)
		: Profiles->CreateExitCheckpoint(Target->GetSessionProfileParticipantId(), Player->GetInventoryComponent(), Checkpoint, Error));
	if (!bCreated)
	{
		UE_LOG(LogPDSession, Warning, TEXT("Raid final checkpoint unavailable; exit continues: Player=%s Error=%s"), *Target->GetName(), *Error);
	}
	const APDRaidGameState* State = GetGameState<APDRaidGameState>();
	const FPDRaidParticipant* Participant = State ? State->FindRaidParticipant(Target->PlayerState) : nullptr;
	if (IsMatchInProgress() && Participant && Participant->State != EPDRaidParticipantState::Extracted)
	{
		/** 런타임 적용 오류가 발생했어도 미탈출 휴대품을 보존하는 최종 결과를 보내지 않습니다. */
		Checkpoint.Items = UPDProfileSubsystem::MakeFailedRaidSnapshot(Checkpoint.Items);
	}
	RemoveDepartingBody(Target);
}

void APDRaidGameMode::AdvanceRaidExits()
{
	for (auto It = ExitCheckpoints.CreateIterator(); It; ++It)
	{
		APDPlayerController* Controller = Cast<APDPlayerController>(It.Key().Get());
		if (!Controller)
		{
			ReturnIssued.Remove(It.Key());
			It.RemoveCurrent();
			continue;
		}
		if (ReturnIssued.Contains(Controller))
		{
			continue;
		}
		/** 저장 대기가 아니라 연결 수명 대기입니다. 원격이 실제 나가기 전 호스트 서버를 닫지 않습니다. */
		if (bHostClosing && Controller == ClosingHost.Get() && ExitCheckpoints.Num() > 1)
		{
			continue;
		}
		ReturnIssued.Add(Controller);
		const APDRaidGameState* State = GetGameState<APDRaidGameState>();
		const FPDRaidParticipant* Participant = State ? State->FindRaidParticipant(Controller->PlayerState) : nullptr;
		Controller->ClientReturnToMainMenu(It.Value(), IsMatchInProgress() && Participant && Participant->State != EPDRaidParticipantState::Extracted);
	}
}

void APDRaidGameMode::NotifyControllerDisconnecting(APlayerController* Controller)
{
	if (!HasAuthority() || !IsValid(Controller) || Controller->GetWorld() != GetWorld()
		|| GetWorld()->bIsTearingDown || bReturnRequested || GetMatchState() == MatchState::LeavingMap)
	{
		return;
	}
	if (Controller->IsLocalController() && !bHostClosing
		&& (IsMatchInProgress() || GetMatchState() == MatchState::WaitingToStart))
	{
		/** 정상 호스트 요청과 달리 강제 종료에는 마지막 RPC 전달을 보장할 수 없습니다. 원격의 단절 복구도 사용합니다. */
		BeginHostRaidExit(Controller, false);
	}
	PrepareDepartingPlayer(Controller);
	RemoveDepartingBody(Controller);
}

void APDRaidGameMode::Logout(AController* Exiting)
{
	if (APDPlayerController* Player = Cast<APDPlayerController>(Exiting))
	{
		RegionPreparedPlayers.Remove(Player);
		RegionPreparationFailures.Remove(Player);
		RegionPreparationTimeouts.Remove(Player);
	}
	APlayerController* Controller = Cast<APlayerController>(Exiting);
	if (!GetWorld()->bIsTearingDown && !bReturnRequested && GetMatchState() != MatchState::LeavingMap)
	{
		/** 다른 Controller 형식에서 사전 훅이 없더라도 결과·명단 정리는 같은 경로로 수행합니다. */
		NotifyControllerDisconnecting(Controller);
		PendingExtractionCompletions.Remove(Exiting ? Exiting->PlayerState.Get() : nullptr);
		if (APDRaidGameState* State = GetGameState<APDRaidGameState>())
		{
			State->RemoveRaidParticipant(Exiting ? Exiting->PlayerState.Get() : nullptr);
		}
		ExitCheckpoints.Remove(Controller);
		ReturnIssued.Remove(Controller);
		if (const APDPlayerController* Target = Cast<APDPlayerController>(Controller))
		{
			if (UPDSessionProfileSubsystem* Profiles = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDSessionProfileSubsystem>() : nullptr)
			{
				Profiles->RemoveParticipant(Target->GetSessionProfileParticipantId());
			}
		}
	}
	InventoryBeforeCorpseLoot.Remove(Exiting ? Exiting->PlayerState.Get() : nullptr);
	Super::Logout(Exiting);
}

void APDRaidGameMode::AddInactivePlayer(APlayerState* PlayerState, APlayerController* PC)
{
	/** 재참가를 차단한 프로토타입에서 인벤토리를 가진 비활성 PlayerState 사본을 남기지 않습니다. */
}

bool APDRaidGameMode::TryEndRaidWithFailure(FString& OutError)
{
	APDRaidGameState* State = GetGameState<APDRaidGameState>();
	if (!HasAuthority() || !IsMatchInProgress() || !State || bHostClosing || bReturnRequested)
	{
		OutError = TEXT("진행 중인 레이드 서버에서만 실패 귀환을 요청할 수 있습니다.");
		return false;
	}
	const TArray<FPDRaidParticipant> Participants = State->GetRaidParticipants();
	for (const FPDRaidParticipant& Participant : Participants)
	{
		PendingExtractionCompletions.Remove(Participant.PlayerState);
		if (State->FailParticipant(Participant.PlayerState))
		{
			EnterSpectating(Participant.PlayerState, false);
		}
	}
	FinalizeRaidIfResolved();
	if (!bReturnRequested)
	{
		OutError = TEXT("결과는 확정했지만 개인 이탈 또는 맵 이동 상태를 확인한 뒤 귀환을 재시도해야 합니다.");
	}
	return bReturnRequested;
}
