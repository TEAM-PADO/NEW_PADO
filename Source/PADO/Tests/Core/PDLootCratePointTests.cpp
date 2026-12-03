#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Core/Raid/PDLootCratePoint.h"
#include "Core/Raid/PDLootPlacementComponent.h"
#include "Core/Raid/PDRaidLootZoneLayout.h"
#include "Inventory/Loot/PDRaidLootDefinition.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLootCratePointTest, "PADO.Core.Raid.LootCratePoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDLootCratePointTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };

	APDLootCratePoint* Base = World->SpawnActor<APDLootCratePoint>();
	APDLootCratePoint* Party3 = World->SpawnActor<APDLootCratePoint>();
	if (!TestNotNull(TEXT("Base point"), Base) || !TestNotNull(TEXT("Party point"), Party3)) return false;
	TestFalse(TEXT("Crate points use the supply crate by default"), Base->BoxClass.IsNull());
	TestNotNull(TEXT("Crate points have a placement transform"), Base->GetPlacementComponent());

	const FGuid Raid = FGuid::NewGuid();
	for (int32 Players = 1; Players <= 4; ++Players)
		TestTrue(TEXT("Base points always spawn"), Base->ShouldSpawn(Raid, Players));

	Party3->MinimumStartingPlayers = 3;
	TestFalse(TEXT("Party point skipped at 1P"), Party3->ShouldSpawn(Raid, 1));
	TestFalse(TEXT("Party point skipped at 2P"), Party3->ShouldSpawn(Raid, 2));
	TestTrue(TEXT("Party point at 3P"), Party3->ShouldSpawn(Raid, 3));
	TestTrue(TEXT("Party point at 4P"), Party3->ShouldSpawn(Raid, 4));

	// Luck points roll once per raid and point: repeated checks agree, and the rate follows SpawnChance.
	Base->SpawnChance = 0.4f;
	TestEqual(TEXT("Same raid gives the same luck result"), Base->ShouldSpawn(Raid, 1), Base->ShouldSpawn(Raid, 1));
	int32 Spawned = 0;
	for (int32 Index = 0; Index < 1000; ++Index) Spawned += Base->ShouldSpawn(FGuid::NewGuid(), 1);
	TestTrue(TEXT("Luck points spawn at about their chance"), Spawned > 330 && Spawned < 470);
	Base->SpawnChance = 0.0f;
	TestFalse(TEXT("Zero chance never spawns"), Base->ShouldSpawn(Raid, 4));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCarcassCratePointLayoutTest, "PADO.Core.Raid.CarcassCratePoints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** Carcass uses the Vastatia model: fixed crate points (more than the caps), each zone draws its cap per raid (80/105/130/155), three guaranteed safes. */
bool FPDCarcassCratePointLayoutTest::RunTest(const FString& Parameters)
{
	const auto* Settings = GetDefault<UPDLootPlacementSettings>();
	for (const FPDLootBuildingRule& Rule : Settings->BuildingRules)
		TestFalse(TEXT("Carcass buildings no longer roll BP loot candidates"), Rule.BuildingClass.ToString().Contains(TEXT("BP_Carcass_Building_")));

	const auto* Budget = LoadObject<UPDRaidLootDefinition>(nullptr, TEXT("/Game/PADO/Item/Loot/DA_RaidLoot_Carcass.DA_RaidLoot_Carcass"));
	if (!TestNotNull(TEXT("Carcass loot budget"), Budget)) return false;

	const TCHAR* MapPath = TEXT("/Game/PADO/Levels/L_RaidCarcass_ETC.L_RaidCarcass_ETC");
	const bool bWasLoaded = FindObject<UWorld>(nullptr, MapPath) != nullptr;
	UWorld* Map = LoadObject<UWorld>(nullptr, MapPath);
	ON_SCOPE_EXIT { if (Map && !bWasLoaded) Map->CleanupWorld(); };
	if (!TestNotNull(TEXT("Carcass gameplay sublevel"), Map)) return false;

	const APDRaidLootZoneLayout* Layout = nullptr;
	TArray<const APDLootCratePoint*> Points;
	for (const AActor* Actor : Map->PersistentLevel->Actors)
	{
		if (const auto* L = Cast<APDRaidLootZoneLayout>(Actor)) Layout = L;
		if (const auto* Point = Cast<APDLootCratePoint>(Actor)) Points.Add(Point);
	}
	if (!TestNotNull(TEXT("Carcass loot zone layout"), Layout)) return false;
	TestTrue(TEXT("More candidate points than the 4P cap, so raids differ"), Points.Num() > 155);
	const FVector Origin = Layout->GetRootComponent()->GetRelativeLocation();
	TMap<FName, int32> PerZone;
	int32 Safes = 0;
	for (const APDLootCratePoint* Point : Points)
	{
		TestEqual(TEXT("Every point is eligible; the zone cap does the scaling"), Point->MinimumStartingPlayers, 1);
		TestEqual(TEXT("No luck roll on top of the cap"), Point->SpawnChance, 1.0f);
		TestFalse(TEXT("Crate point has a box class"), Point->BoxClass.IsNull());
		const bool bSafe = Point->BoxClass.ToString().Contains(TEXT("BP_LootBox_Safe"));
		if (bSafe)
		{
			++Safes;
			TestEqual(TEXT("Safes draw from the center budget"), Point->ZoneOverride, FName(TEXT("Carcass_Center")));
		}
		TestEqual(TEXT("Only the safes are guaranteed"), Point->bGuaranteed, bSafe);
		const FName Zone = !Point->ZoneOverride.IsNone() ? Point->ZoneOverride
			: Layout->ResolveZone(Point->GetRootComponent()->GetRelativeLocation(), Origin);
		PerZone.FindOrAdd(Zone)++;
	}
	TestEqual(TEXT("Three jackpot safes"), Safes, 3);
	const int32 Expected[4] = {80, 105, 130, 155};
	for (int32 Players = 1; Players <= 4; ++Players)
	{
		int32 Total = 0;
		for (const FPDRaidLootZone& Zone : Budget->Zones)
		{
			const int32 Cap = Zone.GetBoxCount(Players);
			TestTrue(*FString::Printf(TEXT("%s has a cap at %dP"), *Zone.ZoneId.ToString(), Players), Cap > 0);
			TestTrue(*FString::Printf(TEXT("%s has enough points at %dP"), *Zone.ZoneId.ToString(), Players), PerZone.FindRef(Zone.ZoneId) >= Cap);
			Total += Cap;
		}
		TestEqual(*FString::Printf(TEXT("Boxes drawn at %dP"), Players), Total, Expected[Players - 1]);
	}
	return true;
}

#endif
