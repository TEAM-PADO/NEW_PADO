#include "Core/Raid/PDRaidGameMode.h"

#include "PADO.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Character/PDPlayerController.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"

APDRaidGameMode::APDRaidGameMode()
{
	bUseSeamlessTravel = true;
	GameStateClass = APDRaidGameState::StaticClass();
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
	UPDGameFlowSubsystem* Flow = GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>();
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
	UE_LOG(LogPDSession, Display, TEXT("Raid: temporary party return approved; settlement and saving are not connected."));
	return true;
}

void APDRaidGameMode::RestoreAfterTravelFailure()
{
	bReturnRequested = false;
	SetMatchState(MatchState::InProgress);
}
