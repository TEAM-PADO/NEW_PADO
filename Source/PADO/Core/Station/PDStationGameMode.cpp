#include "Core/Station/PDStationGameMode.h"

#include "Core/Session/PDSessionAccess.h"
#include "Core/Session/PDSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"

APDStationGameMode::APDStationGameMode()
{
	bDelayedStart = true;
}

void APDStationGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (!ErrorMessage.IsEmpty())
	{
		return;
	}

	if (!bNewPlayerAdmissionOpen)
	{
		ErrorMessage = TEXT("The station is no longer accepting new players.");
		return;
	}

	UPDSessionSubsystem* SessionSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDSessionSubsystem>() : nullptr;
	if (!SessionSubsystem)
	{
		ErrorMessage = TEXT("The station session is unavailable.");
		return;
	}

	if (SessionSubsystem->IsCurrentSessionFull())
	{
		ErrorMessage = TEXT("The session is full.");
		return;
	}

	if (!SessionSubsystem->IsActiveSessionPasswordProtected())
	{
		return;
	}

	if (!UniqueId.IsValid())
	{
		ErrorMessage = TEXT("A valid Steam identity is required to join this room.");
		return;
	}

	const FString SteamId = UniqueId.ToString();
	const FDateTime Now = FDateTime::UtcNow();
	if (IsRetryBlocked(SteamId, Now))
	{
		ErrorMessage = TEXT("Too many incorrect password attempts. Please try again later.");
		return;
	}

	const FString Password = UGameplayStatics::ParseOption(Options, PDSessionAccess::PasswordOptionName);
	if (!SessionSubsystem->VerifyActiveSessionPassword(Password))
	{
		RegisterPasswordFailure(SteamId, Now);
		ErrorMessage = TEXT("The room password is incorrect.");
		return;
	}

	PasswordAttemptsBySteamId.Remove(SteamId);
}

void APDStationGameMode::SetNewPlayerAdmissionOpen(const bool bInNewPlayerAdmissionOpen)
{
	bNewPlayerAdmissionOpen = bInNewPlayerAdmissionOpen;
}

bool APDStationGameMode::IsRetryBlocked(const FString& SteamId, const FDateTime& Now) const
{
	const FPasswordAttemptState* AttemptState = PasswordAttemptsBySteamId.Find(SteamId);
	return AttemptState && AttemptState->RetryAllowedAt > Now;
}

void APDStationGameMode::RegisterPasswordFailure(const FString& SteamId, const FDateTime& Now)
{
	FPasswordAttemptState& AttemptState = PasswordAttemptsBySteamId.FindOrAdd(SteamId);
	++AttemptState.FailureCount;
	if (AttemptState.FailureCount >= 5)
	{
		AttemptState.FailureCount = 0;
		AttemptState.RetryAllowedAt = Now + FTimespan::FromSeconds(60.0);
	}
}
