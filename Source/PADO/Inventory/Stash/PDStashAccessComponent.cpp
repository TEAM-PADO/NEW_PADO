#include "PADO/Inventory/Stash/PDStashAccessComponent.h"

#include "GameFramework/Actor.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"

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

#undef LOCTEXT_NAMESPACE
