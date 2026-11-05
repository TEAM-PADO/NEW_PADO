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
	// 정거장 참가자의 준비 완료 제한은 플레이어 규칙이다. PlayerState 없는 AI의 소지품은 서버가 관리한다.
	return Player ? Station->CanExchangeItems(Player) : Cast<APawn>(Participant) != nullptr;
}
