#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Tests/PDTestWorldUtils.h"
#include "Inventory/Loot/PDStartingSupplyBoxActor.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/Loot/PDStartingSupplyDefinition.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Core/Raid/PDRaidGameState.h"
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
	FPDItemContainer PartiallyFull(2, 0);
	const FPDItemInstance ExistingAmmo = FPDItemInstance::MakeNew(Ammo, 30);
	TestEqual(TEXT("Existing ammo fits"), PartiallyFull.TryAddAll(ExistingAmmo, *Catalog), EPDItemContainerResult::Success);
	TestFalse(TEXT("Partial ammo refill cannot commit any supply"), Supply->TryPopulate(1, *Catalog, PartiallyFull, Error));
	TestEqual(TEXT("Existing ammo quantity survives failed supply"), PartiallyFull.CountByItemId(Ammo), 30);
	TestEqual(TEXT("Earlier weapon grant is rolled back"), PartiallyFull.CountByItemId(Weapon), 0);
	TestEqual(TEXT("Existing slots survive failed supply"), PartiallyFull.GetUsedSlotCount(), 1);
	TestTrue(TEXT("Existing item identity and state survive failed supply"),
		PartiallyFull.GetEntries()[0].Item == ExistingAmmo);
	FPDItemContainer WeightLimited(12, 1.5f);
	TestFalse(TEXT("Partial addition due to weight rejects whole supply"), Supply->TryPopulate(1, *Catalog, WeightLimited, Error));
	TestTrue(TEXT("No partial supply on weight failure"), WeightLimited.IsEmpty());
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
	TestFalse(TEXT("Oversized valid integer quantity rejects without allocating every stack"), Supply->TryPopulate(1, *Catalog, Empty, Error));

	// 의뢰 완료자 몫: 완료자는 탄, 미완료자는 총. 참가자 수를 넘는 완료 수는 잘린다.
	const FName Quest(TEXT("Quest_SupplyTest"));
	UPDStartingSupplyDefinition* Upgrade = MakeSupply();
	Upgrade->Entries[0].QuestRule = EPDStartingSupplyQuestRule::QuestNotCompleted;Upgrade->Entries[0].QuestId = Quest;
	Upgrade->Entries[1].QuestRule = EPDStartingSupplyQuestRule::QuestCompleted;Upgrade->Entries[1].QuestId = Quest;
	TestTrue(TEXT("Supply reports its quest"), Upgrade->GetReferencedQuests().Contains(Quest) && Upgrade->GetReferencedQuests().Num() == 1);
	const int32 Cases[][3] = {{0, 3, 0}, {1, 2, 60}, {3, 0, 180}, {9, 0, 180}};
	for (const auto& Case : Cases)
	{
		FPDItemContainer Plan(12, 0);
		TMap<FName, int32> Done;Done.Add(Quest, Case[0]);
		TestTrue(TEXT("Quest-split supply fits"), Upgrade->TryPopulate(3, *Catalog, Plan, Error, Done));
		TestEqual(TEXT("Players without the quest keep the base item"), Plan.CountByItemId(Weapon), Case[1]);
		TestEqual(TEXT("Only completers receive the upgrade"), Plan.CountByItemId(Ammo), Case[2]);
	}
	FPDItemContainer NoProgress(12, 0);
	TestTrue(TEXT("Missing quest progress counts as nobody"), Upgrade->TryPopulate(2, *Catalog, NoProgress, Error));
	TestEqual(TEXT("Nobody completed keeps every base item"), NoProgress.CountByItemId(Weapon), 2);
	FPDStartingSupplyEntry Extra = Upgrade->Entries[0];Extra.QuestRule = EPDStartingSupplyQuestRule::Everyone;
	Upgrade->Entries.Add(Extra);
	FPDItemContainer Mixed(12, 0);
	TMap<FName, int32> OneDone;OneDone.Add(Quest, 1);
	TestTrue(TEXT("Same item may appear under different quest rules"), Upgrade->TryPopulate(2, *Catalog, Mixed, Error, OneDone));
	TestEqual(TEXT("Rules add up per item"), Mixed.CountByItemId(Weapon), 3);
	Upgrade->Entries.Last().QuestRule = EPDStartingSupplyQuestRule::QuestCompleted;Upgrade->Entries.Last().QuestId = NAME_None;
	FPDItemContainer MissingId(12, 0);
	TestFalse(TEXT("Quest rule without a quest ID is rejected"), Upgrade->TryPopulate(1, *Catalog, MissingId, Error));
	TestTrue(TEXT("Rejected quest rule supplies nothing"), MissingId.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStartingSupplyLifecycleTest, "PADO.Inventory.StartingSupply.ContainerLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStartingSupplyLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace PDStartingSupplyTests;
	// 실제 레이드의 시작 정보가 없으면 공개 초기화 API도 보급을 지급하지 않는다.
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		if (!TestNotNull(TEXT("Unconfirmed raid world"), World)) return false;
		World->SetGameState(World->SpawnActor<APDRaidGameState>());
		APDStartingSupplyBoxActor* Box = World->SpawnActor<APDStartingSupplyBoxActor>();
		Box->SupplyDefinition = MakeSupply();
		Box->GetLootContainer()->SetCatalogOverride(MakeCatalog());
		Box->DispatchBeginPlay();
		TestTrue(TEXT("No supplies before confirmed raid start"), Box->GetLootContainer()->GetEntries().IsEmpty());
		TestFalse(TEXT("Public initialization cannot bypass the actual start gate"), Box->InitializeForRaid(FGuid::NewGuid(), 1));
		PDTestWorldUtils::DestroyTestWorld(World);
	}
	// 인벤토리 수명주기는 레이드 GameState 없는 독립 월드에서 공개 API로 검사한다.
	// 실제 시작 이벤트/고정 인원 계약은 기존 PADO.Core.Raid.StartInfo 테스트가 검사한다.
	for (int32 Count = 1; Count <= 4; ++Count)
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		if (!TestNotNull(TEXT("Raid supply world"), World)) return false;
		APDStartingSupplyBoxActor* Box = World->SpawnActor<APDStartingSupplyBoxActor>();
		Box->SupplyDefinition = MakeSupply();
		UPDLootContainerComponent* Loot = Box->GetLootContainer();
		Loot->SetCatalogOverride(MakeCatalog());
		Box->DispatchBeginPlay();
		TestTrue(TEXT("No automatic random supply at BeginPlay"), Loot->GetEntries().IsEmpty());
		TestEqual(TEXT("Supply is immediately identifiable"), Loot->GetRevealSecondsPerItem(), 0.f);
		const FGuid RaidId = FGuid::NewGuid();
		TestTrue(TEXT("Public server API initializes supply"), Box->InitializeForRaid(RaidId, Count));
		TestEqual(TEXT("Initialized count is fixed"), Box->GetInitializedPlayerCount(), Count);
		TestEqual(TEXT("Pistols for confirmed participants"), Loot->GetContainer().CountByItemId(Weapon), Count);
		TestEqual(TEXT("Ammo for confirmed participants"), Loot->GetContainer().CountByItemId(Ammo), Count * 60);
		APlayerState* Viewer = World->SpawnActor<APlayerState>();Loot->ServerBeginViewing(Viewer);
		for (const FPDItemContainerEntry& Entry : Loot->GetEntries())
			TestTrue(TEXT("All supplies visible without waiting"), Loot->IsRevealedFor(Viewer, Entry.Item.InstanceId));
		Loot->ServerEndViewing(Viewer);
		FPDItemContainer Remaining = Loot->GetContainer();
		TestEqual(TEXT("Take one pistol"), Remaining.TryConsumeByItemId(Weapon, 1), EPDItemContainerResult::Success);
		Loot->ServerCommitContainer(MoveTemp(Remaining));
		TestFalse(TEXT("Repeated initialization cannot refill"), Box->InitializeForRaid(RaidId, Count));
		TestFalse(TEXT("Different ID cannot reset same crate"), Box->InitializeForRaid(FGuid::NewGuid(), Count));
		Loot->ServerBeginViewing(Viewer);Loot->ServerEndViewing(Viewer);
		TestEqual(TEXT("Reopen cannot regenerate taken supplies"), Loot->GetContainer().CountByItemId(Weapon), Count - 1);
		APDStartingSupplyBoxActor* Duplicate = World->SpawnActor<APDStartingSupplyBoxActor>();
		Duplicate->SupplyDefinition = Box->SupplyDefinition;Duplicate->GetLootContainer()->SetCatalogOverride(Loot->GetCatalog() ? const_cast<UPDItemCatalog*>(Loot->GetCatalog()) : nullptr);
		TestFalse(TEXT("Second crate cannot duplicate the same raid's full supplies"), Duplicate->InitializeForRaid(RaidId, Count));
		PDTestWorldUtils::DestroyTestWorld(World);
	}
	return true;
}

#endif
