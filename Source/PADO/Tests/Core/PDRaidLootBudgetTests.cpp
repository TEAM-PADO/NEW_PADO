#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "Engine/StaticMesh.h"
#include "Inventory/Loot/PDRaidLootDefinition.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Engine/AssetManager.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Core/Raid/PDLootPlacementComponent.h"
#include "Core/Raid/PDRaidLootZoneLayout.h"
#include "Components/SceneComponent.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemySpawnManager.h"
#include "AI/RangedEnemy/Equipment/PDAIEquipmentComponent.h"
#include "AI/RangedEnemy/Equipment/PDAIEquipmentPreset.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "Item/Trait/PDItemAmmoTrait.h"
#include "Tests/PDTestWorldUtils.h"

namespace PDRaidLootBudgetTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MaterialA, "Item.Id.Test.RaidLoot.MaterialA");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MaterialB, "Item.Id.Test.RaidLoot.MaterialB");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ammo, "Item.Id.Test.RaidLoot.Ammo");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Weapon, "Item.Id.Test.RaidLoot.Weapon");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Caliber, "Item.Caliber.Test.RaidLoot");

	UPDItemCatalog* LoadGameCatalog(FString& OutError)
	{
		UAssetManager& Manager = UAssetManager::Get();
		TArray<FPrimaryAssetId> Ids;
		Manager.GetPrimaryAssetIdList(UPDItemDefinition::PrimaryAssetType, Ids);
		TArray<UPDItemDefinition*> Definitions;
		for (const FPrimaryAssetId& Id : Ids)
		{
			if (auto* Item = Cast<UPDItemDefinition>(Manager.GetPrimaryAssetPath(Id).TryLoad())) Definitions.Add(Item);
		}
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
		return Catalog->Initialize(Definitions, OutError) ? Catalog : nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidLootBudgetTest, "PADO.Core.Raid.LootBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaidLootBudgetTest::RunTest(const FString& Parameters)
{
	using namespace PDRaidLootBudgetTests;
	UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
	TArray<UPDItemDefinition*> Definitions;
	for (FGameplayTag Id : {MaterialA.GetTag(), MaterialB.GetTag()})
	{
		auto* Definition = NewObject<UPDItemDefinition>();
		Definition->ItemId = Id;
		Definition->MaxStackSize = 2;
		Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
		Definitions.Add(Definition);
	}
	FString Error;
	if (!TestTrue(TEXT("Budget catalog initializes"), Catalog->Initialize(Definitions, Error))) return false;
	auto* Budget = NewObject<UPDRaidLootDefinition>();
	FPDRaidLootZone& Zone = Budget->Zones.AddDefaulted_GetRef();
	Zone.ZoneId = TEXT("Tutorial");
	FPDRaidLootGoal& A = Zone.Items.AddDefaulted_GetRef(); A.ItemId = MaterialA; A.GoalPerPlayer = 3;
	FPDRaidLootGoal& B = Zone.Items.AddDefaulted_GetRef(); B.ItemId = MaterialB; B.GoalPerPlayer = 1;
	for (int32 Players = 1; Players <= 4; ++Players)
	{
		TArray<FPDItemContainer> Boxes;
		Boxes.Init(FPDItemContainer(4, 0.f), 3);
		FRandomStream Random(Players);
		TestTrue(TEXT("1-4 player full budget fits across boxes"), Budget->PopulateZone(TEXT("Tutorial"), Players, *Catalog, Random, Boxes, Error));
		int32 TotalA = 0, TotalB = 0;
		TSet<FGuid> Ids;
		for (const auto& Box : Boxes)
		{
			TotalA += Box.CountByItemId(MaterialA); TotalB += Box.CountByItemId(MaterialB);
			TestTrue(TEXT("Containers keep valid stacks and slot limits"), Box.Validate(*Catalog, Error));
			for (const auto& Entry : Box.GetEntries())
			{
				TestFalse(TEXT("Each distributed stack has a unique identity"), Ids.Contains(Entry.Item.InstanceId));
				Ids.Add(Entry.Item.InstanceId);
			}
		}
		TestEqual(TEXT("Material A uses ceiling(goal * 1.5 * initial players)"), TotalA, FMath::CeilToInt32(3 * 1.5 * Players));
		TestEqual(TEXT("Odd goals scale before rounding, not after"), TotalB, FMath::CeilToInt32(1.5 * Players));
	}
	TArray<FPDItemContainer> Tight{FPDItemContainer(1, 0.f)};
	Tight[0].TryAddAll(FPDItemInstance::MakeNew(MaterialA, 1), *Catalog);
	FRandomStream Random(42);
	TestFalse(TEXT("Insufficient slots rejects the whole zone"), Budget->PopulateZone(TEXT("Tutorial"), 4, *Catalog, Random, Tight, Error));
	TestEqual(TEXT("No partial loot is committed on overflow"), Tight[0].CountByItemId(MaterialA), 1);
	TestEqual(TEXT("No second item leaks on overflow"), Tight[0].CountByItemId(MaterialB), 0);
	TArray<FPDItemContainer> Empty;
	TestFalse(TEXT("Missing zone boxes is an error"), Budget->PopulateZone(TEXT("Tutorial"), 1, *Catalog, Random, Empty, Error));
	TestFalse(TEXT("Unknown zone cannot receive another zone's loot"), Budget->PopulateZone(TEXT("North"), 1, *Catalog, Random, Tight, Error));
	TestFalse(TEXT("Invalid initial player count is rejected"), Budget->PopulateZone(TEXT("Tutorial"), 5, *Catalog, Random, Tight, Error));
	for (auto* Definition : Definitions) Definition->MaxStackSize = 20;
	TArray<FPDItemContainer> Compact{FPDItemContainer(1, 0.f), FPDItemContainer(1, 0.f)};
	TestTrue(TEXT("Partial spread stacks are repacked so later required kinds still fit"), Budget->PopulateZone(TEXT("Tutorial"), 1, *Catalog, Random, Compact, Error));
	TestEqual(TEXT("Repacking preserves all first-kind items"), Compact[0].CountByItemId(MaterialA) + Compact[1].CountByItemId(MaterialA), 5);
	TestEqual(TEXT("Repacking preserves all second-kind items"), Compact[0].CountByItemId(MaterialB) + Compact[1].CountByItemId(MaterialB), 2);
	const FPDRaidLootGoal Duplicate = Budget->Zones[0].Items[0];
	Budget->Zones[0].Items.Add(Duplicate);
	TestFalse(TEXT("Duplicate goal would double loot and is rejected"), Budget->ValidateBudget(Catalog, Error));
	Budget->Zones[0].Items.Pop();
	Budget->Zones[0].Items[0].GoalPerPlayer = MAX_int32;
	TestFalse(TEXT("Quantity overflow is rejected"), Budget->ValidateBudget(Catalog, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidLootBundleTest, "PADO.Core.Raid.LootBundles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaidLootBundleTest::RunTest(const FString& Parameters)
{
	using namespace PDRaidLootBudgetTests;
	auto* Material = NewObject<UPDItemDefinition>();
	Material->ItemId = MaterialA;
	Material->MaxStackSize = 20;
	Material->Presentation.StaticMesh = NewObject<UStaticMesh>(Material);
	auto* Ammunition = NewObject<UPDItemDefinition>();
	Ammunition->ItemId = Ammo;
	Ammunition->MaxStackSize = 60; // Deliberately not divisible by a 24-round magazine.
	Ammunition->Presentation.StaticMesh = NewObject<UStaticMesh>(Ammunition);
	auto* AmmoTrait = NewObject<UPDItemAmmoTrait>(Ammunition);
	AmmoTrait->Caliber = Caliber;
	Ammunition->Traits.Add(AmmoTrait);
	auto* Gun = NewObject<UPDItemDefinition>();
	Gun->ItemId = Weapon;
	Gun->MaxStackSize = 1;
	Gun->Presentation.StaticMesh = NewObject<UStaticMesh>(Gun);
	auto* Magazine = NewObject<UPDItemMagazineTrait>(Gun);
	Magazine->Caliber = Caliber;
	Magazine->Capacity = 24;
	Magazine->StartingAmmoItemId = Ammo;
	Gun->Traits.Add(Magazine);
	auto* Catalog = NewObject<UPDItemCatalog>();
	FString Error;
	if (!TestTrue(TEXT("Magazine fixture initializes"), Catalog->Initialize({Material, Ammunition, Gun}, Error))) { AddError(Error); return false; }
	TestEqual(TEXT("Ammo bundle reads the actual weapon capacity"), Catalog->FindBundleSize(Ammo), 24);
	TestEqual(TEXT("Ordinary materials remain individual units"), Catalog->FindBundleSize(MaterialA), 1);
	auto* Budget = NewObject<UPDRaidLootDefinition>();
	auto& Zone = Budget->Zones.AddDefaulted_GetRef();
	Zone.ZoneId = TEXT("Bundles");
	auto& MaterialGoal = Zone.Items.AddDefaulted_GetRef(); MaterialGoal.ItemId = MaterialA; MaterialGoal.GoalPerPlayer = 20;
	auto& AmmoGoal = Zone.Items.AddDefaulted_GetRef(); AmmoGoal.ItemId = Ammo; AmmoGoal.GoalPerPlayer = 17;
	TSet<FString> Layouts;
	bool bMultipleMaterials = false, bDifferentKinds = false;
	for (int32 Players = 1; Players <= 4; ++Players)
	{
		for (int32 Seed = 0; Seed < 32; ++Seed)
		{
			TArray<FPDItemContainer> Boxes; Boxes.Init(FPDItemContainer(3, 0.f), 12);
			FRandomStream Random(Seed);
			if (!TestTrue(TEXT("All bundles fit"), Budget->PopulateZone(Zone.ZoneId, Players, *Catalog, Random, Boxes, Error))) { AddError(Error); return false; }
			int32 TotalMaterial = 0, TotalAmmo = 0;
			FString Layout;
			TSet<int32> KindCounts;
			for (const auto& Box : Boxes)
			{
				TestFalse(TEXT("Enough bundles fill every box"), Box.IsEmpty());
				TestTrue(TEXT("Distributed stacks stay valid"), Box.Validate(*Catalog, Error));
				int32 ExpectedSlot = 0;
				for (const auto& Entry : Box.GetEntries()) TestEqual(TEXT("Initial loot has no leading or internal slot gaps"), Entry.SlotIndex, ExpectedSlot++);
				const int32 Materials = Box.CountByItemId(MaterialA), Rounds = Box.CountByItemId(Ammo);
				TotalMaterial += Materials; TotalAmmo += Rounds;
				bMultipleMaterials |= Materials > 1;
				KindCounts.Add((Materials > 0 ? 1 : 0) + (Rounds > 0 ? 1 : 0));
				Layout += FString::Printf(TEXT("%d/%d;"), Materials, Rounds);
				for (const auto& Entry : Box.GetEntries())
					if (Entry.Item.ItemId == Ammo) TestEqual(TEXT("Every ammo stack contains full magazines, including after merging"), Entry.Item.Quantity % 24, 0);
			}
			TestEqual(TEXT("Material supply is conserved"), TotalMaterial, 30 * Players);
			TestEqual(TEXT("Ammo rounds up once for the zone, never once per box"), TotalAmmo, FMath::CeilToInt32(17 * Players * 1.5 / 24) * 24);
			if (Players == 1) Layouts.Add(Layout);
			bDifferentKinds |= KindCounts.Num() > 1;
		}
	}
	TestTrue(TEXT("The seed changes the loot layout"), Layouts.Num() > 1);
	TestTrue(TEXT("Materials can appear in multi-item bundles"), bMultipleMaterials);
	TestTrue(TEXT("Boxes have different numbers of item kinds"), bDifferentKinds);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidLootZoneAreasTest, "PADO.Core.Raid.LootZoneAreas",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaidLootZoneAreasTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Loot layout world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Layout = World->SpawnActor<APDRaidLootZoneLayout>();
	if (!TestNotNull(TEXT("Loot layout"), Layout)) return false;
	auto* Budget = NewObject<UPDRaidLootDefinition>();
	const FName West(TEXT("West")), East(TEXT("East")), Center(TEXT("Center"));
	for (FName Id : {West, East, Center})
	{
		Budget->Zones.AddDefaulted_GetRef().ZoneId = Id;
	}
	Layout->OuterZoneId = Center;
	Layout->Areas = {{West, {0., -50.}, {30., 20.}}, {East, {0., 50.}, {30., 20.}}};
	TestTrue(TEXT("Both directions match the budget"), Layout->IsValidFor(*Budget));
	const FVector Origin(12000., -2000., 200.);
	TestEqual(TEXT("West and east can differ at the same distance"), Layout->ResolveZone(Origin + FVector(0., -5000., 0.), Origin), West);
	TestEqual(TEXT("East region uses its authored bounds"), Layout->ResolveZone(Origin + FVector(3000., 5000., -500.), Origin), East);
	TestEqual(TEXT("Buildings outside the rectangles use the fallback"), Layout->ResolveZone(Origin + FVector(3100., 5000., 0.), Origin), Center);
	Layout->Areas[1].HalfExtentMeters.Y = 0.;
	TestFalse(TEXT("A rectangle needs two positive half extents"), Layout->IsValidFor(*Budget));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDVastatiaPlaySetupTest, "PADO.Core.Raid.VastatiaPlaySetup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCarcassFieldAmmoTest, "PADO.Core.Raid.CarcassFieldAmmo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDCarcassFieldAmmoTest::RunTest(const FString& Parameters)
{
	const auto* Budget = LoadObject<UPDRaidLootDefinition>(nullptr, TEXT("/Game/PADO/Item/Loot/DA_RaidLoot_Carcass.DA_RaidLoot_Carcass"));
	if (!TestNotNull(TEXT("Carcass loot budget"), Budget)) return false;
	FString Error;
	const UPDItemCatalog* Catalog = PDRaidLootBudgetTests::LoadGameCatalog(Error);
	if (!Catalog || !Budget->ValidateBudget(Catalog, Error))
	{
		AddError(Error);
		return false;
	}
	const FGameplayTag AP = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.ArmorPiercing"));
	const FGameplayTag Basic = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Basic"));
	TestEqual(TEXT("Carcass supplies one complete rifle magazine per starting player"), Catalog->FindBundleSize(AP), 24);
	for (const FName RequiredZone : {FName(TEXT("Carcass_East")), FName(TEXT("Carcass_South"))})
	{
		TestTrue(TEXT("Field supply zone exists"), Budget->Zones.ContainsByPredicate(
			[RequiredZone](const FPDRaidLootZone& Zone) { return Zone.ZoneId == RequiredZone; }));
	}
	for (int32 Players = 1; Players <= 4; ++Players)
	{
		FRandomStream Random(Players);
		for (const FPDRaidLootZone& Zone : Budget->Zones)
		{
			TArray<FPDItemContainer> Boxes;
			Boxes.Init(FPDItemContainer(8, 0.f), 7);
			if (!Budget->PopulateZone(Zone.ZoneId, Players, *Catalog, Random, Boxes, Error))
			{
				AddError(Error);
				return false;
			}
			const FGameplayTag SniperAP = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Sniper.ArmorPiercing"));
			const FGameplayTag SniperBasic = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Sniper.Basic"));
			int32 TotalAP = 0, TotalBasic = 0, TotalSniperAP = 0, TotalSniperBasic = 0;
			for (const FPDItemContainer& Box : Boxes)
			{
				TotalAP += Box.CountByItemId(AP);
				TotalBasic += Box.CountByItemId(Basic);
				TotalSniperAP += Box.CountByItemId(SniperAP);
				TotalSniperBasic += Box.CountByItemId(SniperBasic);
			}
			// 2026-12-01 rebalance: rifle AP one magazine per player in the south entry and in the center.
			const bool bRifleAPZone = Zone.ZoneId == TEXT("Carcass_South") || Zone.ZoneId == TEXT("Carcass_Center");
			TestEqual(TEXT("Rifle AP magazine per player in south and center only"), TotalAP, bRifleAPZone ? 24 * Players : 0);
			// Goal 2 x 1.5 per player, rounded up to whole 4-round magazines: 4 / 8 / 12 / 12.
			const int32 SniperRounds = FMath::DivideAndRoundUp(3 * Players, 4) * 4;
			TestEqual(TEXT("Sniper AP magazines in the center only"), TotalSniperAP, Zone.ZoneId == TEXT("Carcass_Center") ? SniperRounds : 0);
			TestEqual(TEXT("Sniper basic magazines in the east only"), TotalSniperBasic, Zone.ZoneId == TEXT("Carcass_East") ? SniperRounds : 0);
			if (Zone.ZoneId == TEXT("Carcass_South")) TestTrue(TEXT("Southern entry still supplies ordinary rifle ammo"), TotalBasic > 0);
		}
	}
	return true;
}

bool FPDVastatiaPlaySetupTest::RunTest(const FString& Parameters)
{
	auto* Budget = LoadObject<UPDRaidLootDefinition>(nullptr, TEXT("/Game/PADO/Item/Loot/DA_RaidLoot_Vastatia.DA_RaidLoot_Vastatia"));
	if (!TestNotNull(TEXT("Configured Vastatia budget is shipped as an asset"), Budget)) return false;
	FString Error;
	const UPDItemCatalog* Catalog = PDRaidLootBudgetTests::LoadGameCatalog(Error);
	if (!TestNotNull(TEXT("Real item catalog initializes"), Catalog)) { AddError(Error); return false; }
	if (!TestTrue(TEXT("All configured loot is present in the real catalog"), Budget->ValidateBudget(Catalog, Error))) { AddError(Error); return false; }
	const TCHAR* MapPath=TEXT("/Game/PADO/Levels/L_RaidJGE.L_RaidJGE");
	const TCHAR* AIMapPath=TEXT("/Game/PADO/Levels/L_RaidJGE_ETC.L_RaidJGE_ETC");
	const bool bMapWasLoaded=FindObject<UWorld>(nullptr,MapPath)!=nullptr;
	const bool bAIMapWasLoaded=FindObject<UWorld>(nullptr,AIMapPath)!=nullptr;
	auto* Map = LoadObject<UWorld>(nullptr,MapPath);
	auto* AIMap = LoadObject<UWorld>(nullptr,AIMapPath);
	// Loading a world asset initializes world subsystems. Deinitialize only worlds this
	// fixture loaded, so a later UI test's GC cannot destroy an initialized subsystem.
	ON_SCOPE_EXIT
	{
		if (AIMap && !bAIMapWasLoaded) AIMap->CleanupWorld();
		if (Map && !bMapWasLoaded) Map->CleanupWorld();
	};
	if (!TestNotNull(TEXT("Vastatia map"), Map) || !TestNotNull(TEXT("Vastatia enemy sublevel"), AIMap)) return false;
	const APDRaidLootZoneLayout* Layout = nullptr;
	for (const AActor* Actor : AIMap->PersistentLevel->Actors)
	{
		if (const auto* Candidate = Cast<APDRaidLootZoneLayout>(Actor))
		{
			if (!TestNull(TEXT("The enemy sublevel has only one loot layout"), Layout)) return false;
			Layout = Candidate;
		}
	}
	if (!TestNotNull(TEXT("The loot layout is saved in the enemy sublevel"), Layout)
		|| !TestTrue(TEXT("Layout boundaries and budget zones agree"), Layout->IsValidFor(*Budget))) return false;
	// These packages are loaded without registering scene components.
	const FVector Origin = Layout->GetRootComponent()->GetRelativeLocation();
	const auto* Settings = GetDefault<UPDLootPlacementSettings>();
	TMap<FName, TArray<int32>> MinimumBoxes;
	TMap<FName, int32> BuildingsPerZone;
	int32 Buildings = 0;
	for (AActor* Actor : Map->PersistentLevel->Actors)
	{
		if (!Actor) continue;
		for (const auto& Rule : Settings->BuildingRules)
		{
			UClass* BuildingClass = Rule.BuildingClass.LoadSynchronous();
			if (!BuildingClass || !Actor->IsA(BuildingClass)) continue;
			++Buildings;
			const FName Zone = Layout->ResolveZone(Actor->GetRootComponent()->GetRelativeLocation(), Origin);
			BuildingsPerZone.FindOrAdd(Zone)++;
			TArray<int32>& Counts = MinimumBoxes.FindOrAdd(Zone);
			if (Counts.IsEmpty()) Counts.Init(0, 4);
			for (int32 N = 1; N <= 4; ++N)
			{
				FPDLootCountRange Range;
				if (Rule.TryGetCountRange(N, Range)) Counts[N - 1] += Range.MinBoxCount;
			}
			break;
		}
	}
	TestEqual(TEXT("All 31 existing buildings participate"), Buildings, 31);
	TestEqual(TEXT("Four progression zones are represented"), MinimumBoxes.Num(), 4);
	TestEqual(TEXT("Tutorial building count is preserved"), BuildingsPerZone.FindRef(TEXT("1_Tutorial")), 6);
	TestEqual(TEXT("South building count is preserved"), BuildingsPerZone.FindRef(TEXT("2_South")), 8);
	TestEqual(TEXT("Middle building count is preserved"), BuildingsPerZone.FindRef(TEXT("3_Middle")), 9);
	TestEqual(TEXT("North building count is preserved"), BuildingsPerZone.FindRef(TEXT("4_North")), 8);
	for (const auto& Zone : Budget->Zones)
	{
		const auto* Counts = MinimumBoxes.Find(Zone.ZoneId);
		if (!TestNotNull(TEXT("Budget zone has real buildings"), Counts)) continue;
		for (int32 N = 1; N <= 4; ++N)
		{
			TArray<FPDItemContainer> Boxes;
			Boxes.Init(FPDItemContainer(8, 0.f), (*Counts)[N - 1]);
			FRandomStream Random(N * 47);
			if (!TestTrue(TEXT("Full real zone budget fits even at minimum 1-4 player box count"), Budget->PopulateZone(Zone.ZoneId, N, *Catalog, Random, Boxes, Error))) { AddError(Error); continue; }
			for (const auto& Goal : Zone.Items)
			{
				int32 Actual = 0, Expected = 0;
				Budget->GetQuantity(Goal, N, Expected, Catalog);
				for (const auto& Box : Boxes) Actual += Box.CountByItemId(Goal.ItemId);
				TestEqual(TEXT("No configured material, ammo or consumable was lost"), Actual, Expected);
			}
			for (const auto& Box : Boxes)
				for (const auto& Entry : Box.GetEntries())
					TestEqual(TEXT("Real loot never splits an ammo magazine"), Entry.Item.Quantity % Catalog->FindBundleSize(Entry.Item.ItemId), 0);
		}
	}
	int32 Enemies = 0, Wanderers = 0, SpawnManagers = 0;
	TMap<FString, int32> Roles;
	for (AActor* Actor : AIMap->PersistentLevel->Actors)
	{
		if (const auto* SpawnManager = Cast<APDRangedEnemySpawnManager>(Actor))
		{
			++SpawnManagers;
			TestFalse(TEXT("Vastatia has automatic reinforcement disabled"), SpawnManager->bSpawningEnabled);
		}
		auto* Enemy = Cast<APDRangedEnemy>(Actor);
		if (!Enemy) continue;
		++Enemies;
		Wanderers += Enemy->GetPatrolRoute() == nullptr;
		const auto* Preset = Enemy->GetAIEquipmentComponent()->GetEquipmentPreset();
		if (!TestNotNull(TEXT("Placed enemy has a loadout"), Preset)) continue;
		Roles.FindOrAdd(Preset->GetName())++;
		// 2026-12-01: every gun-carrying enemy refills its reserve so it keeps fighting; the reserve is one magazine.
		TestNotNull(TEXT("Vastatia refills combat ammunition"), Preset->AmmoSupplyPolicy.Get());
		if (!TestNotNull(TEXT("All placed enemies have a primary weapon"), Preset->PrimaryWeapon.Get())) continue;
		const auto* Magazine = Preset->PrimaryWeapon->FindTrait<UPDItemMagazineTrait>();
		if (!TestNotNull(TEXT("Weapon uses a real magazine"), Magazine)) continue;
		TestEqual(TEXT("One compatible starting ammo kind"), Preset->StartingItems.Num(), 1);
		if (Preset->StartingItems.Num() == 1)
		{
			const auto& Supply = Preset->StartingItems[0];
			TestEqual(TEXT("One magazine of refilled reserve ammunition"), Supply.Quantity, Magazine->Capacity);
			TestTrue(TEXT("Starting ammunition fits the held weapon"), Supply.Definition && Catalog->IsAmmoFor(Supply.Definition->ItemId, *Magazine));
		}
	}
	TestEqual(TEXT("Placed vigilante count"), Enemies, 20);
	TestEqual(TEXT("All placed vigilantes wander"), Wanderers, Enemies);
	TestEqual(TEXT("Vastatia has one spawn manager"), SpawnManagers, 1);
	TestEqual(TEXT("Unarmored pistol"), Roles.FindRef(TEXT("DA_Vastatia_Unarmored_Pistol")), 5);
	TestEqual(TEXT("Unarmored shotgun"), Roles.FindRef(TEXT("DA_Vastatia_Unarmored_Shotgun")), 2);
	TestEqual(TEXT("Light shotgun"), Roles.FindRef(TEXT("DA_Vastatia_Light_Shotgun")), 3);
	TestEqual(TEXT("Light rifle"), Roles.FindRef(TEXT("DA_Vastatia_Light_Rifle")), 6);
	TestEqual(TEXT("Tactical rifle"), Roles.FindRef(TEXT("DA_Vastatia_Tactical_Rifle")), 4);
	return true;
}
#endif
