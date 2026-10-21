#include "PADO/Inventory/Stash/PDStashAccessComponent.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "UObject/UObjectIterator.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameState.h"

#define LOCTEXT_NAMESPACE "PDStashAccess"

UPDStashAccessComponent::UPDStashAccessComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	DisplayName = LOCTEXT("StashTitle", "창고");
}

bool UPDStashAccessComponent::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	return Context.Instigator && Context.Instigator->IsAlive() &&
		UPDInventoryCommandComponent::FindForPawn(Context.Instigator) != nullptr;
}

bool UPDStashAccessComponent::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	const AActor* Owner = GetOwner();
	UPDInventoryCommandComponent* Commands = Context.Instigator
		? UPDInventoryCommandComponent::FindForPawn(Context.Instigator)
		: nullptr;
	return Owner && Owner->HasAuthority() && Commands && Commands->ServerOpenStash(this);
}

FVector UPDStashAccessComponent::GetAccessLocation() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorLocation() : FVector::ZeroVector;
}

UPDStashAccessComponent* UPDStashAccessComponent::FindInventoryStash(const UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	if (const APDStationGameState* Station = World->GetGameState<APDStationGameState>())
	{
		return Station->GetInventoryStashAccess();
	}
	if (World->GetGameState<APDRaidGameState>()) return nullptr;
	// 인벤토리를 열 때만 찾으므로 전체를 훑어도 된다. 맵에 놓인 창고는 서버와 클라이언트에 같이 있다.
	for (TObjectIterator<UPDStashAccessComponent> It; It; ++It)
	{
		UPDStashAccessComponent* Access = *It;
		if (IsValid(Access) && Access->bOpenWithInventory && Access->IsRegistered() && Access->GetWorld() == World)
		{
			return Access;
		}
	}
	return nullptr;
}

#undef LOCTEXT_NAMESPACE
