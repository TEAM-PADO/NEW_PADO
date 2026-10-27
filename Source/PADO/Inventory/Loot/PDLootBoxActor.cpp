#include "PADO/Inventory/Loot/PDLootBoxActor.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Inventory/Loot/PDLootContainerComponent.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"

APDLootBoxActor::APDLootBoxActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetUpdateFrequency(10.0f);

	BoxMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BoxMesh"));
	BoxMesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	SetRootComponent(BoxMesh);

	LootContainer = CreateDefaultSubobject<UPDLootContainerComponent>(TEXT("LootContainer"));
}

bool APDLootBoxActor::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	return LootContainer && Context.Instigator && Context.Instigator->IsAlive() &&
		UPDInventoryCommandComponent::FindForPawn(Context.Instigator) != nullptr;
}

bool APDLootBoxActor::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	UPDInventoryCommandComponent* Commands = Context.Instigator
		? UPDInventoryCommandComponent::FindForPawn(Context.Instigator)
		: nullptr;
	return HasAuthority() && Commands && Commands->ServerOpenContainer(LootContainer);
}
