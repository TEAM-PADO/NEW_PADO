#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Core/Raid/PDLootCratePoint.h"
#include "Core/Raid/PDLootFloorCheck.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLootFloorCheckTest, "PADO.Core.Raid.LootFloorCheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** Boxes must not sit on rubble or hang over a ledge: the five-point floor check rejects them and the relocation finds flat floor nearby. */
bool FPDLootFloorCheckTest::RunTest(const FString& Parameters)
{
	using namespace PDLootFloor;
	auto MakeProbes = [](const double A, const double B, const double C, const double D, const double E)
	{
		TArray<FProbe> Probes;
		for (const double Z : {A, B, C, D, E}) { FProbe P; P.bHit = true; P.Z = Z; Probes.Add(P); }
		return Probes;
	};
	TestTrue(TEXT("Level floor is flat"), EvaluateProbes(MakeProbes(0, 0, 0.5, 1, 0), 0.5) == EResult::Flat);
	TestTrue(TEXT("One corner on a 12 cm lump is uneven"), EvaluateProbes(MakeProbes(12, 0, 0, 0, 0), 12.5) == EResult::Uneven);
	TArray<FProbe> Hanging = MakeProbes(0, 0, 0, 0, 0);
	Hanging[3].bHit = false;
	TestTrue(TEXT("A corner over a drop is floating"), EvaluateProbes(Hanging, 0.5) == EResult::Floating);
	TestTrue(TEXT("Box held 8 cm above the floor is floating"), EvaluateProbes(MakeProbes(0, 0, 0, 0, 0), 8.0) == EResult::Floating);
	TArray<FProbe> OnRubble = MakeProbes(0, 0, 0, 0, 0);
	OnRubble[4].bDebris = true;
	TestTrue(TEXT("Rubble under the box is rejected even when level"), EvaluateProbes(OnRubble, 0.5) == EResult::Debris);
	TArray<FProbe> Slope = MakeProbes(0, 0, 0, 0, 0);
	Slope[1].NormalZ = 0.8;
	TestTrue(TEXT("Steep floor is rejected"), EvaluateProbes(Slope, 0.5) == EResult::Steep);
	TArray<FProbe> Ground = MakeProbes(0, 3, 6, 9, 4);
	for (FProbe& P : Ground) { P.bLandscape = true; P.NormalZ = 0.97; }
	TestTrue(TEXT("Gentle landscape slope (9 cm) is accepted"), EvaluateProbes(Ground, 9.5) == EResult::Flat);
	Ground[3].bLandscape = false;
	TestTrue(TEXT("The same 9 cm on a building floor is uneven"), EvaluateProbes(Ground, 9.5) == EResult::Uneven);
	TArray<FProbe> Nothing;
	Nothing.SetNum(5);
	TestTrue(TEXT("No floor at all is left alone"), IsAcceptable(EvaluateProbes(Nothing, 0.0)));
	TestTrue(TEXT("Rubble mesh names"), IsDebrisMeshName(TEXT("SM_Rubble_Pile_03")) && IsDebrisMeshName(TEXT("SM_Debris_Concrete_A")));
	TestFalse(TEXT("Floor slab is not rubble"), IsDebrisMeshName(TEXT("SM_Floor_Concrete_01")));

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Engine cube"), Cube)) return false;
	auto SpawnCube = [World, Cube](const FVector& Center, const FVector& Size, const bool bMovable)
	{
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(Center, FRotator::ZeroRotator);
		Actor->GetStaticMeshComponent()->SetMobility(bMovable ? EComponentMobility::Movable : EComponentMobility::Static);
		Actor->GetStaticMeshComponent()->SetStaticMesh(Cube);
		Actor->GetStaticMeshComponent()->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Actor->SetActorScale3D(Size / 100.0);
		return Actor;
	};
	// 4 m floor slab with its top at Z=0, a 30 cm lump of 12 cm under one corner of the box.
	SpawnCube(FVector(0, 0, -10), FVector(400, 400, 20), false);
	SpawnCube(FVector(25, 15, 6), FVector(30, 30, 12), false);
	AStaticMeshActor* Box = SpawnCube(FVector(10, 0, 12.5 + 20), FVector(60, 40, 40), true);
	TestTrue(TEXT("Box resting on the lump fails the floor check"), !IsAcceptable(CheckActorFloor(World, *Box)));
	double MovedCm = 0.0;
	TestTrue(TEXT("Flat floor is found within 60 cm"), MoveToFlatSpot(World, *Box, MovedCm));
	TestTrue(TEXT("Moved sideways"), MovedCm > 0.0 && MovedCm <= MaxRelocateCm);
	TestTrue(TEXT("Moved box is flat"), CheckActorFloor(World, *Box) == EResult::Flat);
	TestTrue(TEXT("Moved box sits on the slab"), FMath::IsNearlyEqual(Box->GetActorLocation().Z - 20.0, 0.5, 1.0));
	Box->SetActorLocation(FVector(-100, -100, 20.5));
	TestTrue(TEXT("Box on the bare slab is flat"), CheckActorFloor(World, *Box) == EResult::Flat);
	Box->SetActorLocation(FVector(190, 0, 20.5));
	TestTrue(TEXT("Box hanging over the slab edge is floating"), CheckActorFloor(World, *Box) == EResult::Floating);
	Box->SetActorLocation(FVector(5000, 0, 20.5));
	TestTrue(TEXT("Box with no floor anywhere is left alone"), CheckActorFloor(World, *Box) == EResult::NoFloor);
	return true;
}

#endif
