#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Tests/PDTestWorldUtils.h"
#include "Inventory/Loot/PDStartingSupplyBoxActor.h"
#include "Inventory/Loot/PDStartingSupplyDefinition.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/PlayerState.h"

namespace PDStartingSupplyTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Weapon, "Test.StartingSupply.Weapon");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ammo, "Test.StartingSupply.Ammo");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Unknown, "Test.StartingSupply.Unknown");

	UPDItemCatalog* MakeCatalog()
	{
		UPDItemDefinition* Gun = NewObject<UPDItemDefinition>();
		Gun->ItemId = Weapon; Gun->MaxStackSize = 1; Gun->Weight = 1;
		UPDItemDefinition* Rounds = NewObject<UPDItemDefinition>();
		Rounds->ItemId = Ammo; Rounds->MaxStackSize = 60; Rounds->Weight = .01f;
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
		FString Error;
		return Catalog->Initialize({Gun, Rounds}, Error) ? Catalog : nullptr;
	}

	UPDStartingSupplyDefinition* MakeSupply()
	{
		UPDStartingSupplyDefinition* Supply = NewObject<UPDStartingSupplyDefinition>();
		FPDStartingSupplyEntry Gun; Gun.ItemId = Weapon; Gun.QuantityPerPlayer = 1;
		FPDStartingSupplyEntry Rounds; Rounds.ItemId = Ammo; Rounds.QuantityPerPlayer = 60;
		Supply->Entries = {Gun, Rounds};
		return Supply;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStartingSupplyAtomicTest, "PADO.Inventory.StartingSupply.AtomicPlan",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStartingSupplyAtomicTest::RunTest(const FString& Parameters)
{
	using namespace PDStartingSupplyTests;
	UPDItemCatalog* Catalog = MakeCatalog();
	if (!TestNotNull(TEXT("Supply test catalog"), Catalog)) return false;
	UPDStartingSupplyDefinition* Supply = MakeSupply();
	FString Error;
	for (int32 Count = 1; Count <= 4; ++Count)
	{
		FPDItemContainer Plan(12, 0);
		TestTrue(TEXT("Per-player supply fits"), Supply->TryPopulate(Count, *Catalog, Plan, Error));
		TestEqual(TEXT("One weapon per player"), Plan.CountByItemId(Weapon), Count);
		TestEqual(TEXT("Sixty rounds per player"), Plan.CountByItemId(Ammo), Count * 60);
		TestEqual(TEXT("Independent guns and legal ammo stacks"), Plan.GetUsedSlotCount(), Count * 2);
		TestTrue(TEXT("Planned instances validate"), Plan.Validate(*Catalog, Error));
	}
	FPDItemContainer Small(1, 0);
	TestFalse(TEXT("Not enough slots rejects whole supply"), Supply->TryPopulate(4, *Catalog, Small, Error));
	TestTrue(TEXT("No partial supply on slot failure"), Small.IsEmpty());
	TestFalse(TEXT("Zero participants rejected"), Supply->TryPopulate(0, *Catalog, Small, Error));
	TestFalse(TEXT("Five participants rejected"), Supply->TryPopulate(5, *Catalog, Small, Error));
	FPDItemContainer Empty(12, 0);
	FPDStartingSupplyEntry Invalid; Invalid.ItemId = Unknown;
	Supply->Entries.Add(Invalid);
	TestFalse(TEXT("Unknown later item rejects earlier items too"), Supply->TryPopulate(1, *Catalog, Empty, Error));
	TestTrue(TEXT("Unknown item failure is atomic"), Empty.IsEmpty());
	Supply->Entries.Pop();
	const FPDStartingSupplyEntry DuplicateEntry = Supply->Entries[0];
	Supply->Entries.Add(DuplicateEntry);
	TestFalse(TEXT("Duplicate configuration rejected"), Supply->TryPopulate(1, *Catalog, Empty, Error));
	Supply->Entries.Pop();Supply->Entries[1].QuantityPerPlayer = MAX_int32;
	TestFalse(TEXT("Quantity multiplication cannot overflow"), Supply->TryPopulate(4, *Catalog, Empty, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStartingSupplyLifecycleTest, "PADO.Inventory.StartingSupply.RaidLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStartingSupplyLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace PDStartingSupplyTests;
	for (int32 Count = 1; Count <= 4; ++Count)
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		if (!TestNotNull(TEXT("Raid supply world"), World)) return false;
		APDRaidGameMode* Mode = World->SpawnActor<APDRaidGameMode>();
		APDRaidGameState* State = World->SpawnActor<APDRaidGameState>();
		Mode->GameState = State;Mode->GameSession = World->SpawnActor<AGameSession>();
		World->SetGameState(State);
		State->PlayerArray.Reset();
		for (int32 I = 0; I < Count; ++I) State->PlayerArray.AddUnique(World->SpawnActor<APlayerState>());
		APDStartingSupplyBoxActor* Box = World->SpawnActor<APDStartingSupplyBoxActor>();
		Box->SupplyDefinition = MakeSupply();
		UPDLootContainerComponent* Loot = Box->GetLootContainer();
		Loot->SetCatalogOverride(MakeCatalog());
		Box->DispatchBeginPlay();
		TestTrue(TEXT("No supplies before confirmed raid start"), Loot->GetEntries().IsEmpty());
		TestFalse(TEXT("Temporary level initialization cannot bypass the actual start gate"), Box->InitializeForRaid(FGuid::NewGuid(), Count));
		TestEqual(TEXT("Supply is immediately identifiable"), Loot->GetRevealSecondsPerItem(), 0.f);
		Mode->RaidId = FGuid::NewGuid();
		Mode->HandleMatchHasStarted();
		TestEqual(TEXT("Actual start event initializes fixed count"), Box->GetInitializedPlayerCount(), Count);
		TestEqual(TEXT("Pistols for confirmed participants"), Loot->GetContainer().CountByItemId(Weapon), Count);
		TestEqual(TEXT("Ammo for confirmed participants"), Loot->GetContainer().CountByItemId(Ammo), Count * 60);
		APlayerState* Viewer = State->PlayerArray[0];Loot->ServerBeginViewing(Viewer);
		for (const FPDItemContainerEntry& Entry : Loot->GetEntries())
			TestTrue(TEXT("All supplies visible without waiting"), Loot->IsRevealedFor(Viewer, Entry.Item.InstanceId));
		Loot->ServerEndViewing(Viewer);
		FPDItemContainer Remaining = Loot->GetContainer();
		TestEqual(TEXT("Take one pistol"), Remaining.TryConsumeByItemId(Weapon, 1), EPDItemContainerResult::Success);
		Loot->ServerCommitContainer(MoveTemp(Remaining));
		State->PlayerArray.Pop();Mode->HandleMatchHasStarted();
		TestFalse(TEXT("Duplicate start callback cannot refill"), Box->InitializeForRaid(Mode->RaidId, Count));
		TestFalse(TEXT("Different ID cannot reset same crate"), Box->InitializeForRaid(FGuid::NewGuid(), Count));
		Loot->ServerBeginViewing(Viewer);Loot->ServerEndViewing(Viewer);
		TestEqual(TEXT("Departure/reopen cannot regenerate taken supplies"), Loot->GetContainer().CountByItemId(Weapon), Count - 1);
		APDStartingSupplyBoxActor* Duplicate = World->SpawnActor<APDStartingSupplyBoxActor>();
		Duplicate->SupplyDefinition = Box->SupplyDefinition;Duplicate->GetLootContainer()->SetCatalogOverride(Loot->GetCatalog() ? const_cast<UPDItemCatalog*>(Loot->GetCatalog()) : nullptr);
		TestFalse(TEXT("Second crate cannot duplicate the same raid's full supplies"), Duplicate->InitializeForRaid(Mode->RaidId, Count));
		PDTestWorldUtils::DestroyTestWorld(World);
	}
	return true;
}

#endif
