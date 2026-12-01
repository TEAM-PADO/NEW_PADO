#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Core/Raid/PDLootCratePoint.h"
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

#endif
