#include "UI/Testing/PDOTYQuestTestGameMode.h"
#include "UI/Testing/PDOTYQuestTestPlayerController.h"
#include "GameFramework/Pawn.h"
APDOTYQuestTestGameMode::APDOTYQuestTestGameMode()
{
 PlayerControllerClass = APDOTYQuestTestPlayerController::StaticClass();
}
void APDOTYQuestTestGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
 // Resolve after engine/plugin initialization, rather than during native CDO registration.
 DefaultPawnClass = LoadClass<APawn>(nullptr, TEXT("/Game/PADO/Player/BP_PADOPlayer.BP_PADOPlayer_C"));
 Super::InitGame(MapName, Options, ErrorMessage);
}
