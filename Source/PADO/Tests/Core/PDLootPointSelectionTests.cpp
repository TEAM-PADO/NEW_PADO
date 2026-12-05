#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Engine/StaticMesh.h"
#include "Inventory/Loot/PDRaidLootDefinition.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"

namespace PDLootPointSelectionTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Rounds, "Item.Id.Test.LootPoint.Rounds");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Cloth, "Item.Id.Test.LootPoint.Cloth");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLootPointSelectionTest, "PADO.Core.Raid.LootPointSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 구역 상자 수 상한: 후보 중 정해진 수만 뽑고, 보장 지점은 항상 포함하고, 가까운 후보는 함께 뽑지 않는다. */
bool FPDLootPointSelectionTest::RunTest(const FString& Parameters)
{
	using namespace PDLootPointSelectionTests;
	TArray<FVector> Locations;
	TArray<bool> Guaranteed;
	// 20 pairs: the two points of a pair are 1 m apart, pairs are 20 m apart.
	for (int32 Pair = 0; Pair < 20; ++Pair)
	{
		Locations.Add(FVector(Pair * 2000.0, 0.0, 0.0));
		Locations.Add(FVector(Pair * 2000.0 + 100.0, 0.0, 0.0));
		Guaranteed.Add(false);
		Guaranteed.Add(false);
	}
	Guaranteed[7] = true;
	TSet<int32> SeenAcrossRaids;
	for (int32 Seed = 0; Seed < 50; ++Seed)
	{
		FRandomStream Random(Seed), Again(Seed);
		TArray<int32> Picked, PickedAgain;
		UPDRaidLootDefinition::SelectBoxPoints(Locations, Guaranteed, 12, 400.0, Random, Picked);
		UPDRaidLootDefinition::SelectBoxPoints(Locations, Guaranteed, 12, 400.0, Again, PickedAgain);
		TestEqual(TEXT("Cap is met exactly when enough points exist"), Picked.Num(), 12);
		TestTrue(TEXT("Same seed draws the same points"), Picked == PickedAgain);
		TestTrue(TEXT("Guaranteed point is always drawn"), Picked.Contains(7));
		TestEqual(TEXT("No point is drawn twice"), TSet<int32>(Picked).Num(), Picked.Num());
		for (const int32 A : Picked) for (const int32 B : Picked)
			if (A != B) TestTrue(TEXT("Neighbours inside the spacing are not drawn together"), FVector::Dist(Locations[A], Locations[B]) >= 400.0);
		SeenAcrossRaids.Append(Picked);
	}
	TestTrue(TEXT("Different raids use different spots"), SeenAcrossRaids.Num() > 30);

	FRandomStream Random(1);
	TArray<int32> Picked;
	UPDRaidLootDefinition::SelectBoxPoints(Locations, Guaranteed, 30, 400.0, Random, Picked);
	TestEqual(TEXT("Spacing relaxes instead of leaving the cap unmet"), Picked.Num(), 30);
	UPDRaidLootDefinition::SelectBoxPoints(Locations, Guaranteed, 100, 400.0, Random, Picked);
	TestEqual(TEXT("A cap above the candidate count takes every point"), Picked.Num(), Locations.Num());
	UPDRaidLootDefinition::SelectBoxPoints(Locations, Guaranteed, 0, 400.0, Random, Picked);
	TestEqual(TEXT("Zero cap draws nothing"), Picked.Num(), 0);

	// Box-count validation and the cap getter.
	auto* Budget = NewObject<UPDRaidLootDefinition>();
	FPDRaidLootZone& Zone = Budget->Zones.AddDefaulted_GetRef();
	Zone.ZoneId = TEXT("Z");
	FPDRaidLootGoal& Ammo = Zone.Items.AddDefaulted_GetRef(); Ammo.ItemId = Rounds; Ammo.GoalPerPlayer = 8; Ammo.PreferredKinds = {TEXT("Ammo")};
	FPDRaidLootGoal& Fabric = Zone.Items.AddDefaulted_GetRef(); Fabric.ItemId = Cloth; Fabric.GoalPerPlayer = 8; Fabric.PreferredKinds = {TEXT("Cabinet")};
	FString Error;
	TestEqual(TEXT("No cap by default"), Zone.GetBoxCount(2), 0);
	TestTrue(TEXT("Uncapped budget is valid"), Budget->ValidateBudget(nullptr, Error));
	Zone.BoxCountByPlayers = {10, 12, 14};
	TestFalse(TEXT("Box counts need four entries"), Budget->ValidateBudget(nullptr, Error));
	Zone.BoxCountByPlayers = {10, 12, 11, 14};
	TestFalse(TEXT("Box counts cannot shrink with more players"), Budget->ValidateBudget(nullptr, Error));
	Zone.BoxCountByPlayers = {10, 12, 14, 16};
	TestTrue(TEXT("Four rising counts are valid"), Budget->ValidateBudget(nullptr, Error));
	TestEqual(TEXT("Cap follows the starting player count"), Zone.GetBoxCount(3), 14);

	// Preferred kinds: ammo lands in ammo boxes, cloth in cabinets, and the totals stay exact.
	UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
	TArray<UPDItemDefinition*> Definitions;
	for (const FGameplayTag Id : {Rounds.GetTag(), Cloth.GetTag()})
	{
		auto* Definition = NewObject<UPDItemDefinition>();
		Definition->ItemId = Id;
		Definition->MaxStackSize = 10;
		Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
		Definitions.Add(Definition);
	}
	if (!TestTrue(TEXT("Catalog initializes"), Catalog->Initialize(Definitions, Error))) return false;
	Budget->PreferredKindChance = 1.0f;
	const TArray<FName> Kinds{TEXT("Ammo"), TEXT("Cabinet"), TEXT("Ammo"), TEXT("Cabinet"), TEXT("Tools"), TEXT("Tools")};
	for (int32 Players = 1; Players <= 4; ++Players)
	{
		TArray<FPDItemContainer> Boxes;
		Boxes.Init(FPDItemContainer(12, 0.f), Kinds.Num());
		FRandomStream Fill(100 + Players);
		if (!TestTrue(TEXT("Budget with preferences fits"), Budget->PopulateZone(TEXT("Z"), Players, *Catalog, Fill, Boxes, Error, Kinds))) { AddError(Error); return false; }
		int32 RoundsTotal = 0, ClothTotal = 0, RoundsRight = 0, ClothRight = 0;
		for (int32 I = 0; I < Boxes.Num(); ++I)
		{
			RoundsTotal += Boxes[I].CountByItemId(Rounds); ClothTotal += Boxes[I].CountByItemId(Cloth);
			if (Kinds[I] == TEXT("Ammo")) RoundsRight += Boxes[I].CountByItemId(Rounds);
			if (Kinds[I] == TEXT("Cabinet")) ClothRight += Boxes[I].CountByItemId(Cloth);
		}
		TestEqual(TEXT("Preference keeps the ammo total"), RoundsTotal, 12 * Players);
		TestEqual(TEXT("Preference keeps the cloth total"), ClothTotal, 12 * Players);
		// Empty boxes may borrow a bundle afterwards, so most (not all) of each item sits in its own kind.
		TestTrue(TEXT("Most ammo sits in ammo boxes"), RoundsRight * 2 > RoundsTotal);
		TestTrue(TEXT("Most cloth sits in cabinets"), ClothRight * 2 > ClothTotal);
	}
	// Without kinds the call behaves as before.
	TArray<FPDItemContainer> Plain;
	Plain.Init(FPDItemContainer(12, 0.f), 3);
	FRandomStream Fill(5);
	TestTrue(TEXT("Kinds are optional"), Budget->PopulateZone(TEXT("Z"), 1, *Catalog, Fill, Plain, Error));
	return true;
}

#endif
