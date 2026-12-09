#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AI/Boss/Octo/PDOcto.h"
#include "AI/Boss/Octo/PDOctoConfigData.h"
#include "AI/PDStartingPartyHealth.h"
#include "AI/Raider/PDRaiderStatsData.h"
#include "AI/RangedEnemy/Equipment/PDAIEquipmentPreset.h"
#include "AI/Zombie/PDZombie.h"
#include "AI/Zombie/PDZombieStatsData.h"
#include "AI/Zombie/Elite/PDZombieElite.h"
#include "Inventory/Loot/PDLootTable.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCarcassBalanceTest, "PADO.AI.CarcassBalance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDCarcassBalanceTests
{
	template <typename T>
	const T* ReadProperty(const UObject& Object, const TCHAR* Name)
	{
		const FProperty* Property = Object.GetClass()->FindPropertyByName(Name);
		return Property ? Property->ContainerPtrToValuePtr<T>(&Object) : nullptr;
	}

	const UPDZombieStatsData* ZombieStats(const TCHAR* Path)
	{
		const UClass* Class = LoadClass<APDZombie>(nullptr, Path);
		return Class ? &Class->GetDefaultObject<APDZombie>()->GetStats() : nullptr;
	}

	/** Every set roll item and every chance roll item, keyed by tag name. Sub tables are followed once. */
	void Collect(const UPDLootTable& Table, TMap<FName, int32>& OutChances)
	{
		for (const FPDLootRoll& Roll : Table.Rolls)
		{
			int32 TotalWeight = 0;
			for (const FPDLootEntry& Entry : Roll.Pool) TotalWeight += Entry.Weight;
			for (const FPDLootEntry& Entry : Roll.Pool)
			{
				if (Entry.SubTable) Collect(*Entry.SubTable, OutChances);
				if (!Entry.ItemId.IsValid()) continue;
				const int32 Percent = Roll.MaxPicks == 0 ? 100 : Entry.Weight * 100 / FMath::Max(1, TotalWeight);
				OutChances.FindOrAdd(Entry.ItemId.GetTagName()) += Percent;
			}
		}
	}
}

bool FPDCarcassBalanceTest::RunTest(const FString& Parameters)
{
	using namespace PDCarcassBalanceTests;

	// Zombies: the weakest Carcass enemies.
	const UPDZombieStatsData* Normal = ZombieStats(TEXT("/Game/PADO/AI/BluePrints/Zombie/BP_PDZombie.BP_PDZombie_C"));
	const UPDZombieStatsData* Thrower = ZombieStats(TEXT("/Game/PADO/AI/BluePrints/Zombie/BP_PDZombie_Thrower.BP_PDZombie_Thrower_C"));
	if (!TestNotNull(TEXT("Normal zombie stats"), Normal) || !TestNotNull(TEXT("Thrower zombie stats"), Thrower)) return false;
	TestEqual(TEXT("Normal zombie health"), Normal->MaxHealth, 120.0f);
	TestEqual(TEXT("Thrower zombie health"), Thrower->MaxHealth, 100.0f);
	TestTrue(TEXT("Thrower keeps its ranged attack"), Thrower->bCanThrow);

	// Elites: the same doubled-at-3P multipliers on both elite kinds.
	const UClass* EliteClass = LoadClass<APDZombieElite>(nullptr, TEXT("/Game/PADO/AI/BluePrints/Zombie/Elite/BP_PDZombie_Elite.BP_PDZombie_Elite_C"));
	const UPDRaiderBossStatsData* FlameStats = LoadObject<UPDRaiderBossStatsData>(nullptr,
		TEXT("/Game/PADO/AI/BluePrints/Raider/DA_RaiderStats_Boss.DA_RaiderStats_Boss"));
	const FPDPartyHealthMultipliers* EliteMultipliers = EliteClass
		? ReadProperty<FPDPartyHealthMultipliers>(*EliteClass->GetDefaultObject(), TEXT("PartyHealthMultipliers")) : nullptr;
	if (!TestNotNull(TEXT("Elite zombie multipliers"), EliteMultipliers) || !TestNotNull(TEXT("Flame elite stats"), FlameStats)) return false;
	for (const FPDPartyHealthMultipliers* Multipliers : {EliteMultipliers, &FlameStats->PartyHealthMultipliers})
	{
		TestEqual(TEXT("Elite 1P"), Multipliers->Get(1), 1.0f);
		TestEqual(TEXT("Elite 2P"), Multipliers->Get(2), 1.7f, 0.001f);
		TestEqual(TEXT("Elite 3P, one of two elites"), Multipliers->Get(3), 1.4f, 0.001f);
		TestEqual(TEXT("Elite 4P, one of two elites"), Multipliers->Get(4), 1.7f, 0.001f);
	}
	TestEqual(TEXT("Flame elite base health"), FlameStats->MaxHealth, 500.0f);
	const UPDAIEquipmentPreset* FlameGear = LoadObject<UPDAIEquipmentPreset>(nullptr,
		TEXT("/Game/PADO/AI/BluePrints/Raider/DA_RaiderBoss_Equipment.DA_RaiderBoss_Equipment"));
	if (TestNotNull(TEXT("Flame elite gear"), FlameGear))
	{
		TestTrue(TEXT("Flame elite wears the heavy vest"), FlameGear->Vest && FlameGear->Vest->GetName() == TEXT("DA_Item_Vest_Elite"));
		TestNull(TEXT("Flame elite has no helmet"), FlameGear->Helmet.Get());
	}

	// Carcass gear is tier 2-3 (Vastatia is 0-2). Armor comes only from the worn vest, so it drops on the corpse too.
	const UPDRaiderStatsData* GruntStats = LoadObject<UPDRaiderStatsData>(nullptr,
		TEXT("/Game/PADO/AI/BluePrints/Raider/DA_RaiderStats_Grunt.DA_RaiderStats_Grunt"));
	if (TestNotNull(TEXT("Raider stats"), GruntStats))
	{
		TestEqual(TEXT("Raider health"), GruntStats->MaxHealth, 150.0f);
		TestEqual(TEXT("Raider armor is only its vest"), GruntStats->BodyArmorGrade, 0);
	}
	TestEqual(TEXT("Flame elite armor is only its vest"), FlameStats->BodyArmorGrade, 0);

	// Gun raiders refill a one-magazine reserve so they keep shooting without flooding their corpses.
	for (const TCHAR* Name : {TEXT("DA_Raider_Rifle"), TEXT("DA_Raider_Pistol"), TEXT("DA_Raider_Shotgun"), TEXT("DA_Carcass_Raider_Rifle_Armored")})
	{
		const UPDAIEquipmentPreset* Preset = LoadObject<UPDAIEquipmentPreset>(nullptr,
			*FString::Printf(TEXT("/Game/PADO/AI/BluePrints/Raider/%s.%s"), Name, Name));
		if (!TestNotNull(Name, Preset) || !TestNotNull(TEXT("Raider weapon"), Preset->PrimaryWeapon.Get())) continue;
		const bool bArmored = FCString::Strcmp(Name, TEXT("DA_Carcass_Raider_Rifle_Armored")) == 0;
		TestTrue(TEXT("Raider vest tier"), Preset->Vest && Preset->Vest->GetName() == (bArmored ? TEXT("DA_Item_Vest_Elite") : TEXT("DA_Item_Vest_Advanced")));
		TestNotNull(TEXT("Raider refills its reserve"), Preset->AmmoSupplyPolicy.Get());
		const UPDItemMagazineTrait* Magazine = Preset->PrimaryWeapon->FindTrait<UPDItemMagazineTrait>();
		TestTrue(TEXT("Raider reserve is one magazine"), Magazine && Preset->StartingItems.Num() == 1
			&& Preset->StartingItems[0].Quantity == Magazine->Capacity);
	}

	// Octo: armored body, rewarded headshots, armor-piercing attacks.
	const UClass* OctoClass = LoadClass<APDOcto>(nullptr, TEXT("/Game/PADO/AI/BluePrints/Octo/BP_PDOcto.BP_PDOcto_C"));
	if (!TestNotNull(TEXT("Octo class"), OctoClass)) return false;
	for (const UObject* Octo : {static_cast<const UObject*>(GetDefault<APDOcto>()), static_cast<const UObject*>(OctoClass->GetDefaultObject())})
	{
		const TArray<float>* Health = ReadProperty<TArray<float>>(*Octo, TEXT("MaxHealthByStartingPlayerCount"));
		const int32* Body = ReadProperty<int32>(*Octo, TEXT("BodyArmorGrade"));
		const int32* Head = ReadProperty<int32>(*Octo, TEXT("HeadArmorGrade"));
		TestTrue(TEXT("Octo health by party size"), Health && *Health == TArray<float>({2000.0f, 3400.0f, 4800.0f, 6000.0f}));
		TestTrue(TEXT("Octo body armor 2, head 0"), Body && Head && *Body == 2 && *Head == 0);
	}
	const TArray<FName>* OctoHead = ReadProperty<TArray<FName>>(*OctoClass->GetDefaultObject(), TEXT("HeadHitBones"));
	TestTrue(TEXT("Octo head hit zone"), OctoHead && OctoHead->Contains(FName(TEXT("head"))));
	const UPDOctoConfigData* Octo = LoadObject<UPDOctoConfigData>(nullptr, TEXT("/Game/PADO/AI/BluePrints/Octo/DA/DA_Octo.DA_Octo"));
	if (TestNotNull(TEXT("Octo config"), Octo))
	{
		TestEqual(TEXT("Melee penetration"), Octo->MeleeNormalStrike.Effect.Penetration, 2.0f);
		TestEqual(TEXT("Finisher penetration"), Octo->MeleeFinisherStrike.Effect.Penetration, 2.0f);
		TestEqual(TEXT("Charge penetration"), Octo->ChargeEffect.Penetration, 2.0f);
		TestEqual(TEXT("Leap penetration"), Octo->LeapStrike.Effect.Penetration, 2.0f);
		TestEqual(TEXT("Rock penetration"), Octo->RockImpact.Effect.Penetration, 2.0f);
	}

	// Carcass corpse rewards.
	const TCHAR* Root = TEXT("/Game/PADO/Item/Loot/Enemies/");
	auto Chances = [this, Root](const TCHAR* Name)
	{
		TMap<FName, int32> Result;
		const UPDLootTable* Table = LoadObject<UPDLootTable>(nullptr, *FString::Printf(TEXT("%s%s.%s"), Root, Name, Name));
		if (TestNotNull(Name, Table)) Collect(*Table, Result);
		return Result;
	};
	const FName Core(TEXT("Item.Id.Core.Lesser"));
	const TMap<FName, int32> Raider = Chances(TEXT("DA_LootTable_CarcassRaider"));
	TestEqual(TEXT("Raider guarantees rifle ammo"), Raider.FindRef(FName(TEXT("Item.Id.Ammo.Rifle.Basic"))), 100);
	TestEqual(TEXT("Raider equipment parts chance per try"), Raider.FindRef(FName(TEXT("Item.Id.Material.EquipmentParts"))), 40);
	TestEqual(TEXT("Raider AP chance per try"), Raider.FindRef(FName(TEXT("Item.Id.Ammo.Rifle.ArmorPiercing"))), 15);
	TestFalse(TEXT("Ordinary raiders drop no core"), Raider.Contains(Core));
	const TMap<FName, int32> Armored = Chances(TEXT("DA_LootTable_CarcassRaider_Armored"));
	TestEqual(TEXT("Armored raider core chance"), Armored.FindRef(Core), 30);
	TestEqual(TEXT("Armored raider precision parts chance"), Armored.FindRef(FName(TEXT("Item.Id.Material.PrecisionParts"))), 20);
	TestEqual(TEXT("Elite zombie guarantees a core"), Chances(TEXT("DA_LootTable_CarcassEliteZombie")).FindRef(Core), 100);
	TestEqual(TEXT("Flame elite: one core and a coin flip for another"), Chances(TEXT("DA_LootTable_CarcassFlameElite")).FindRef(Core), 150);
	return true;
}

#endif
