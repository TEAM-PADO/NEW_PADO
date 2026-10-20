// Copyright PADO. All Rights Reserved.
#include "Map/PDMapPingComponent.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Map/PDMapData.h"
#include "Map/PDMapPingState.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDMapPing, Log, All);

UPDMapPingComponent::UPDMapPingComponent()
{
	SetIsReplicatedByDefault(true);
}

UPDMapPingComponent* UPDMapPingComponent::Find(const APlayerController* PlayerController)
{
	return PlayerController ? PlayerController->FindComponentByClass<UPDMapPingComponent>() : nullptr;
}

void UPDMapPingComponent::RequestPing(const FVector& Location)
{
	ServerSetPing(Location);
}

void UPDMapPingComponent::RequestClearPing()
{
	ServerClearPing();
}

void UPDMapPingComponent::ServerSetPing_Implementation(FVector_NetQuantize Location)
{
	const APlayerController* Controller = Cast<APlayerController>(GetOwner());
	APlayerState* Owner = Controller ? Controller->PlayerState : nullptr;
	// Check before spawning so the camp or a finished raid never gets a ping actor.
	EPDMapPingResult Result = APDMapPingState::CanPing(GetWorld(), Owner, Location, UPDMapData::FindForWorld(GetWorld()));
	APDMapPingState* State = Result == EPDMapPingResult::Success ? APDMapPingState::FindOrSpawn(GetWorld()) : nullptr;
	if (State) Result = State->SetPing(Owner, Location);
	UE_LOG(LogPDMapPing, Log, TEXT("Ping %s by %s at %s"), *UEnum::GetValueAsString(Result), Owner ? *Owner->GetPlayerName() : TEXT("none"), *Location.ToString());
}

void UPDMapPingComponent::ServerClearPing_Implementation()
{
	const APlayerController* Controller = Cast<APlayerController>(GetOwner());
	APDMapPingState* State = APDMapPingState::Find(GetWorld());
	const bool bCleared = State && Controller && State->ClearPing(Controller->PlayerState);
	UE_LOG(LogPDMapPing, Log, TEXT("Ping cleared=%d"), bCleared);
}

void UPDMapPingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// A leaving player's ping goes with them. Pruning also catches owners that are already gone.
	const APlayerController* Controller = Cast<APlayerController>(GetOwner());
	if (GetOwner() && GetOwner()->HasAuthority() && Controller)
	{
		if (APDMapPingState* State = APDMapPingState::Find(GetWorld())) State->ClearPing(Controller->PlayerState);
	}
	Super::EndPlay(EndPlayReason);
}
