#include "PADO/AbilitySystem/Rules/PDCampRules.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "PADO/Core/Station/PDStationGameState.h"

namespace PDCampRules
{
	/** 캠프에서는 죽지 않고 이 체력에서 멈춘다. */
	constexpr float CampMinimumHealth = 1.0f;
}

bool PDCampRules::IsInCamp(const AActor* Participant)
{
	const UWorld* World = IsValid(Participant) ? Participant->GetWorld() : nullptr;
	const APDStationGameState* Station = World ? World->GetGameState<APDStationGameState>() : nullptr;
	if (!Station)
	{
		return false;
	}

	const APlayerState* Player = Cast<APlayerState>(Participant);
	if (const APawn* Pawn = Cast<APawn>(Participant))
	{
		Player = Pawn->GetPlayerState();
	}
	return Station->IsPlayerInCamp(Player);
}

bool PDCampRules::WaivesConsumption(const AActor* User)
{
	return IsInCamp(User);
}

float PDCampRules::GetMinimumHealth(const AActor* Owner, float CurrentHealth)
{
	return IsInCamp(Owner) ? FMath::Min(CampMinimumHealth, CurrentHealth) : 0.0f;
}
