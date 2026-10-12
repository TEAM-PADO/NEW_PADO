#include "PADO/Inventory/PDItemExchangePolicy.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "PADO/Core/Station/PDStationGameState.h"

bool PDItemExchangePolicy::CanExchangeItems(AActor* Participant)
{
	const UWorld* World = IsValid(Participant) ? Participant->GetWorld() : nullptr;
	if (!World)
	{
		return false;
	}

	const APDStationGameState* Station = World->GetGameState<APDStationGameState>();
	if (!Station)
	{
		// 레이드 등 정거장 밖의 버리기·줍기는 정거장 규칙으로 제한하지 않는다.
		return true;
	}

	APlayerState* Player = Cast<APlayerState>(Participant);
	if (const APawn* Pawn = Cast<APawn>(Participant))
	{
		Player = Pawn->GetPlayerState<APlayerState>();
	}
	return Station->CanExchangeItems(Player);
}
