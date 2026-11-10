#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AIController.h"
#include "AI/Boss/Hunter/PDHunter.h"
#include "AI/Boss/Hunter/PDHunterCombatComponent.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "Item/Fragment/PDConsumeMagazineAmmoFragment.h"
#include "AbilitySystem/Targeting/PDSelfTargeting.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDItemTestUtils.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterCombatTest, "PADO.AI.Hunter.Combat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterCombatTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Hunter = World->SpawnActorDeferred<APDHunter>(APDHunter::StaticClass(), FTransform());
	Hunter->AutoPossessAI = EAutoPossessAI::Disabled; // 행동 트리가 아닌 공격과 공용 무기 경로를 검증한다.
	Hunter->FinishSpawning(FTransform());
	World->SpawnActor<AAIController>()->Possess(Hunter);
	if (!TestTrue(TEXT("Test hand attachment"), PDCharacterTestUtils::ConfigureHolderSocket(Hunter))) return false;
	Hunter->InitializeAbilitySystem(Cast<UPDAbilitySystemComponent>(Hunter->GetAbilitySystemComponent()), Hunter);
	Hunter->DispatchBeginPlay();
	Hunter->InitializeForRaid(1);
	Hunter->SetEncounterPhase(EPDBossEncounterPhase::Engaged);
	auto* Combat = Hunter->GetCombatComponent();
	auto* Inventory = Hunter->GetInventoryComponent();
	auto* Definition = PDItemTestUtils::MakeHeldItemDefinition(World, 2);
	auto* Fire = NewObject<UPDFireActionDefinition>(Definition);
	Fire->FireMode = EPDFireMode::SemiAutomatic;
	Fire->ActionTargeting = NewObject<UPDSelfTargeting>(Fire);
	auto& Hook = Fire->ActionHooks.AddDefaulted_GetRef();
	Hook.HookTag = TAG_PD_ActionHook_OnExecuteStart;
	Hook.Fragments.Add(NewObject<UPDConsumeMagazineAmmoFragment>(Fire));
	Definition->UseAction = Fire;
	auto* Catalog = NewObject<UPDItemCatalog>(); FString Error;
	if (!TestTrue(*Error, Catalog->Initialize({Definition}, Error))) return false;
	Inventory->SetCatalogOverride(Catalog);
	auto Snapshot = Inventory->MakeSnapshot();
	auto& Entry = Snapshot.Equipment.AddDefaulted_GetRef();
	Entry.SlotIndex = 1;
	Entry.Item = FPDItemInstance::MakeNew(Definition->ItemId, 1);
	Entry.Item.LoadedAmmo = 2;
	if (!TestTrue(*Error, Inventory->ServerApplySnapshot(Snapshot, Error))) return false;
	auto* Target = World->SpawnActor<AActor>();
	// 기본 Actor에는 루트가 없어 위치가 유지되지 않으므로 테스트용 루트를 둔다.
	auto* Root = NewObject<USceneComponent>(Target);
	Target->SetRootComponent(Root); Root->RegisterComponent();
	Target->SetActorLocation(FVector(1000, 0, 0));
	auto Ammo = [&] { FPDItemInstance Item; Inventory->GetEquippedItem(1, Item); return Item.LoadedAmmo; };
	bool bSawEmptyMagazine = false;
	auto Advance = [&](float Seconds, bool Visible = true)
	{
		for (int32 I = 0; I < FMath::RoundToInt(Seconds * 10.f); ++I)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_TimeOnly, .1f);
			Combat->UpdateAttack(Target, Visible, .1f, 3000.f);
			bSawEmptyMagazine |= Ammo() == 0;
		}
	};
	Combat->UpdateAttack(Target, true, 0.f, 3000.f);
	TestEqual(TEXT("Tracking starts"), Combat->GetPhase(), EPDHunterAttackPhase::Tracking);
	Advance(1.4f);
	TestEqual(TEXT("No early shot"), Ammo(), 2);
	Advance(.2f);
	TestEqual(TEXT("Tracking enters lock"), Combat->GetPhase(), EPDHunterAttackPhase::Locked);
	FVector Location; FRotator Before, After;
	Combat->GetShotView(Location, Before);
	Target->SetActorLocation(FVector(1000, 500, 0));
	Advance(.5f, false);
	Combat->GetShotView(Location, After);
	TestTrue(TEXT("Locked direction ignores moving/hidden target"), Before.Equals(After));
	TestEqual(TEXT("No shot before one-second lock"), Ammo(), 2);
	Advance(.7f, false);
	TestEqual(TEXT("Common fire consumes exactly one round"), Ammo(), 1);
	TestEqual(TEXT("Actual shot begins recovery"), Combat->GetPhase(), EPDHunterAttackPhase::Recovery);
	Advance(2.f);
	TestEqual(TEXT("Recovery cannot fire early"), Ammo(), 1);
	Combat->StopAttack();
	Combat->UpdateAttack(Target, true, 0.f, 3000.f);
	Advance(.5f, false);
	TestEqual(TEXT("Half-second sight loss cancels tracking"), Combat->GetPhase(), EPDHunterAttackPhase::Idle);
	Combat->UpdateAttack(Target, true, 0.f, 3000.f);
	Advance(2.8f);
	TestTrue(TEXT("Second real shot consumes final round"), bSawEmptyMagazine);
	Advance(.2f);
	TestEqual(TEXT("Empty magazine uses common reload API"), Ammo(), 2);
	Hunter->EndBossRaid();
	TestEqual(TEXT("Raid end clears attack immediately"), Combat->GetPhase(), EPDHunterAttackPhase::Idle);
	Advance(4.f);
	TestEqual(TEXT("No delayed shot after raid end"), Ammo(), 2);
	return true;
}
#endif
