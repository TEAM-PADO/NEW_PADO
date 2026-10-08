#include "Core/Raid/PDRaidGameState.h"

#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Engine/GameInstance.h"

void APDRaidGameState::HandleMatchIsWaitingToStart()
{
	Super::HandleMatchIsWaitingToStart();
	PublishRaidState();
}

void APDRaidGameState::HandleMatchHasStarted()
{
	Super::HandleMatchHasStarted();
	PublishRaidState();
}

void APDRaidGameState::HandleLeavingMap()
{
	Super::HandleLeavingMap();
	PublishRaidState();
}

void APDRaidGameState::PublishRaidState()
{
	/** Blueprint 미리보기의 GameInstance 없는 초기화 경로를 허용합니다. */
	const UGameInstance* Instance = GetGameInstance();
	if (UPDGameFlowSubsystem* Flow = Instance ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr)
	{
		Flow->RefreshGameplayWorldState(GetWorld());
	}
	OnRaidStateChanged.Broadcast();
}
