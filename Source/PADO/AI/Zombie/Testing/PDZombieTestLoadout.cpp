#include "PDZombieTestLoadout.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Inventory/Struct/PDPersonalItemSnapshot.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Tag/PDItemGameplayTags.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDZombieTestLoadout, Log, All);

namespace PDZombieTestLoadoutRules
{
	constexpr float PollInterval = 0.5f;
	constexpr int32 WeaponSlot = 0;
	constexpr int32 SecondaryWeaponSlot = 1;
}

APDZombieTestLoadout::APDZombieTestLoadout()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	WeaponItemId = TAG_PD_Item_Id_Weapon_AssaultRifle;
}

void APDZombieTestLoadout::BeginPlay()
{
	Super::BeginPlay();
	if (!HasAuthority()) return;
	GetWorldTimerManager().SetTimer(PollTimer, this, &ThisClass::GiveToNewPlayers, PDZombieTestLoadoutRules::PollInterval, true, 0.0f);
}

void APDZombieTestLoadout::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(PollTimer);
	Super::EndPlay(EndPlayReason);
}

void APDZombieTestLoadout::GiveToNewPlayers()
{
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Controller = It->Get();
		UPDInventoryComponent* Inventory = Controller ? UPDInventoryComponent::FindForPawn(Controller->GetPawn()) : nullptr;
		// 무기 능력은 능력 시스템이 준비된 뒤에 붙으므로 그때까지 기다린다.
		if (!Inventory || Supplied.Contains(Inventory) || !Inventory->GetCatalog() || !Inventory->GetAbilitySystem()) continue;
		if (GiveLoadout(*Inventory)) Supplied.Add(Inventory);
	}
}

bool APDZombieTestLoadout::GiveLoadout(UPDInventoryComponent& Inventory) const
{
	GiveWeapon(Inventory, WeaponItemId, PDZombieTestLoadoutRules::WeaponSlot, ReserveAmmo);
	// 두 번째 칸은 비워 두면 샷건이다(샷건도 발사 1회당 소음 1점인지 시험).
	const FGameplayTag Secondary = SecondaryWeaponItemId.IsValid()
		? SecondaryWeaponItemId : FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Weapon.Shotgun"), false);
	if (Secondary.IsValid()) GiveWeapon(Inventory, Secondary, PDZombieTestLoadoutRules::SecondaryWeaponSlot, SecondaryReserveAmmo);
	Inventory.ServerSelectEquipmentSlot(PDZombieTestLoadoutRules::WeaponSlot);
	return true;
}

bool APDZombieTestLoadout::GiveWeapon(UPDInventoryComponent& Inventory, const FGameplayTag WeaponId, const int32 Slot,
	const int32 Reserve) const
{
	const UPDItemDefinition* Weapon = Inventory.GetCatalog()->FindDefinition(WeaponId);
	const UPDItemMagazineTrait* Magazine = Weapon ? Weapon->FindTrait<UPDItemMagazineTrait>() : nullptr;
	if (!Magazine)
	{
		UE_LOG(LogPDZombieTestLoadout, Error, TEXT("%s: %s is not a weapon with a magazine"), *GetName(), *WeaponId.ToString());
		return false;
	}
	FPDPersonalItemSnapshot Plan = Inventory.MakeSnapshot();
	const bool bSlotTaken = Plan.Equipment.ContainsByPredicate([Slot](const FPDItemContainerEntry& Entry) { return Entry.SlotIndex == Slot; });
	if (!bSlotTaken)
	{
		FPDItemContainerEntry& Entry = Plan.Equipment.AddDefaulted_GetRef();
		Entry.SlotIndex = Slot;
		Entry.Item = FPDItemInstance::MakeNew(Weapon->ItemId, 1);
		Entry.Item.LoadedAmmo = Magazine->Capacity;
		Entry.Item.LoadedAmmoItemId = Magazine->StartingAmmoItemId;
		FString Error;
		if (!Inventory.ServerApplySnapshot(Plan, Error))
		{
			UE_LOG(LogPDZombieTestLoadout, Error, TEXT("%s: %s not given: %s"), *GetName(), *WeaponId.ToString(), *Error);
			return false;
		}
	}
	if (Reserve > 0 && Magazine->StartingAmmoItemId.IsValid()) Inventory.ServerCreateItem(Magazine->StartingAmmoItemId, Reserve);
	UE_LOG(LogPDZombieTestLoadout, Display, TEXT("%s: gave %s (slot %d) + %d %s"), *GetName(), *Weapon->ItemId.ToString(), Slot + 1,
		Reserve, *Magazine->StartingAmmoItemId.ToString());
	return true;
}