#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AIController.h"
#include "AI/Boss/Hunter/PDHunter.h"
#include "AI/Boss/Hunter/PDHunterCombatComponent.h"
#include "AI/Boss/Hunter/PDHunterTrap.h"
#include "AI/Boss/Hunter/PDHunterTrapComponent.h"
#include "Engine/CollisionProfile.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "AbilitySystem/Fragment/PDApplyGameplayEffectFragment.h"
#include "AbilitySystem/Targeting/PDAimLineTraceTargeting.h"
#include "Components/BoxComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AI/RangedEnemy/Equipment/PDAIEquipmentPreset.h"
#include "Item/PDWorldItemActor.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Tag/PDItemGameplayTags.h"
#include "Item/Trait/PDItemAmmoTrait.h"
#include "Item/Trait/PDItemMagazineTrait.h"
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
	// 10m 이하는 샷건 거리다. 스나이퍼 순서는 그보다 먼 표적으로 검증한다.
	Target->SetActorLocation(FVector(1500, 0, 0));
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
	Target->SetActorLocation(FVector(1500, 500, 0));
	Advance(.5f, false);
	Combat->GetShotView(Location, After);
	TestTrue(TEXT("Locked direction ignores moving/hidden target"), Before.Equals(After));
	TestEqual(TEXT("No shot before one-second lock"), Ammo(), 2);
	Advance(.7f, false);
	TestEqual(TEXT("Common fire consumes exactly one round"), Ammo(), 1);
	TestEqual(TEXT("Actual shot begins recovery"), Combat->GetPhase(), EPDHunterAttackPhase::Recovery);
	Combat->GetShotView(Location, Before);
	Target->SetActorLocation(FVector(1500, -500, 0));
	Advance(.1f);
	Combat->GetShotView(Location, After);
	TestFalse(TEXT("Recovery view follows the moving visible target instead of the shot direction"), Before.Equals(After));
	TestTrue(TEXT("Recovery focus follows the current visible target"),
		Hunter->GetController<AAIController>()->GetFocalPoint().Equals(Combat->GetAimPoint()));
	Before = After;
	Target->SetActorLocation(FVector(1500, 800, 0));
	Advance(.1f, false);
	Combat->GetShotView(Location, After);
	TestTrue(TEXT("Recovery does not track a hidden target's new location"), Before.Equals(After));
	TestEqual(TEXT("Following the target keeps recovery active"), Combat->GetPhase(), EPDHunterAttackPhase::Recovery);
	Advance(1.8f); // 위 추적 검증의 0.2초를 포함해 기존 후딜 검증 시점을 유지한다.
	TestEqual(TEXT("Recovery cannot fire early"), Ammo(), 1);
	Combat->StopAttack();
	Combat->UpdateAttack(Target, true, 0.f, 3000.f);
	TestEqual(TEXT("Stopping during recovery does not skip the remaining recovery"), Combat->GetPhase(), EPDHunterAttackPhase::Idle);
	Advance(.6f, false);
	Combat->UpdateAttack(Target, true, 0.f, 3000.f);
	TestEqual(TEXT("Tracking restarts after recovery"), Combat->GetPhase(), EPDHunterAttackPhase::Tracking);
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

/**
 * 같은 표적의 거리로 샷건(0번)·스나이퍼(1번)를 고르고 공용 발사 경로로 쏘는지 슬롯·실제 발·탄약으로 확인한다.
 * 한계: 시험 정의는 꺼내기 몽타주와 탄종이 없어 꺼내기가 즉시 끝나고 재장전이 즉시 완료된다.
 * 실제 샷건 정의의 값과 재장전 시간은 PADO.AI.Hunter.WeaponAssets에서 확인한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterWeaponSwitchTest, "PADO.AI.Hunter.WeaponSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterWeaponSwitchTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Hunter = World->SpawnActorDeferred<APDHunter>(APDHunter::StaticClass(), FTransform());
	Hunter->AutoPossessAI = EAutoPossessAI::Disabled;
	Hunter->FinishSpawning(FTransform());
	World->SpawnActor<AAIController>()->Possess(Hunter);
	if (!TestTrue(TEXT("Test hand attachment"), PDCharacterTestUtils::ConfigureHolderSocket(Hunter))) return false;
	Hunter->InitializeAbilitySystem(Cast<UPDAbilitySystemComponent>(Hunter->GetAbilitySystemComponent()), Hunter);
	Hunter->DispatchBeginPlay();
	Hunter->InitializeForRaid(1);
	Hunter->SetEncounterPhase(EPDBossEncounterPhase::Engaged);
	auto* Combat = Hunter->GetCombatComponent();
	// 이 시험은 거리별 무기 선택과 발 간격만 본다. 샷건 교전 한도(발 수·시간)는 PADO.AI.Hunter.ShotgunBurst에서 본다.
	Combat->ShotgunBurstShots = 1000;
	Combat->ShotgunBurstSeconds = 1000.f;
	auto* Inventory = Hunter->GetInventoryComponent();
	auto MakeWeapon = [&](const FGameplayTag ItemId, const int32 Capacity, const EPDFireMode Mode, const float Interval)
	{
		auto* Definition = PDItemTestUtils::MakeHeldItemDefinition(World, Capacity);
		Definition->ItemId = ItemId;
		auto* Fire = NewObject<UPDFireActionDefinition>(Definition);
		Fire->FireMode = Mode;
		Fire->ShotInterval = Interval;
		Fire->ActionTargeting = NewObject<UPDSelfTargeting>(Fire);
		auto& Hook = Fire->ActionHooks.AddDefaulted_GetRef();
		Hook.HookTag = TAG_PD_ActionHook_OnExecuteStart;
		Hook.Fragments.Add(NewObject<UPDConsumeMagazineAmmoFragment>(Fire));
		Definition->UseAction = Fire;
		return Definition;
	};
	// 실제 사냥꾼 샷건처럼 누르고 있는 동안 0.8초마다 쏜다.
	auto* Shotgun = MakeWeapon(TAG_PD_Item_Id_Weapon_AssaultRifle, 6, EPDFireMode::Automatic, .8f);
	auto* Sniper = MakeWeapon(TAG_PD_Item_Id_Weapon_SniperRifle, 2, EPDFireMode::SemiAutomatic, .1f);
	auto* Catalog = NewObject<UPDItemCatalog>(); FString Error;
	if (!TestTrue(*Error, Catalog->Initialize({Shotgun, Sniper}, Error))) return false;
	Inventory->SetCatalogOverride(Catalog);
	auto Snapshot = Inventory->MakeSnapshot();
	auto AddEquipment = [&](const int32 Slot, const UPDItemDefinition& Definition, const int32 Loaded)
	{
		auto& Entry = Snapshot.Equipment.AddDefaulted_GetRef();
		Entry.SlotIndex = Slot;
		Entry.Item = FPDItemInstance::MakeNew(Definition.ItemId, 1);
		Entry.Item.LoadedAmmo = Loaded;
	};
	AddEquipment(0, *Shotgun, 6);
	AddEquipment(1, *Sniper, 2);
	if (!TestTrue(*Error, Inventory->ServerApplySnapshot(Snapshot, Error))) return false;
	auto* Target = World->SpawnActor<AActor>();
	auto* Root = NewObject<USceneComponent>(Target);
	Target->SetRootComponent(Root); Root->RegisterComponent();

	struct FShot { float Time; const UPDItemDefinition* Definition; };
	TArray<FShot> Shots;
	const FDelegateHandle ShotHandle = Hunter->GetHeldItemComponent()->OnLocalShotFired.AddLambda(
		[&](APDWorldItemActor* Item) { Shots.Add({static_cast<float>(World->GetTimeSeconds()), Item->GetItemDefinition()}); });
	ON_SCOPE_EXIT { Hunter->GetHeldItemComponent()->OnLocalShotFired.Remove(ShotHandle); };
	auto Ammo = [&](const int32 Slot) { FPDItemInstance Item; Inventory->GetEquippedItem(Slot, Item); return Item.LoadedAmmo; };
	auto CountShots = [&](const UPDItemDefinition* Definition, const float Since = -1.f)
	{
		int32 Count = 0;
		for (const FShot& Shot : Shots) Count += Shot.Definition == Definition && Shot.Time > Since;
		return Count;
	};
	bool bSniperPhaseDuringShotgun = false;
	auto Advance = [&](const float Seconds, const bool bVisible = true)
	{
		for (int32 I = 0; I < FMath::RoundToInt(Seconds * 10.f); ++I)
		{
			++GFrameCounter;
			// TimeOnly 틱은 타이머를 돌리지 않는다. 공용 발사 반복(FireLoop)은 월드 타이머로 다음 발을 쏜다.
			World->Tick(LEVELTICK_TimeOnly, .1f);
			World->GetTimerManager().Tick(.1f);
			Combat->UpdateAttack(Target, bVisible, .1f, 3000.f);
			const bool bShotgunHeld = Inventory->GetSelectedEquipmentSlot() == 0;
			bSniperPhaseDuringShotgun |= bShotgunHeld && (Combat->IsTracking() || Combat->IsFixedShot());
		}
	};

	// 이미 든 샷건은 정확히 10m까지 유지한다.
	Inventory->ServerSelectEquipmentSlot(0);
	Target->SetActorLocation(FVector(1000, 0, 0));
	Combat->UpdateAttack(Target, true, 0.f, 3000.f);
	TestEqual(TEXT("10m picks the shotgun slot"), Inventory->GetSelectedEquipmentSlot(), 0);
	TestEqual(TEXT("Shotgun has no tracking or lock"), Combat->GetPhase(), EPDHunterAttackPhase::Shotgun);
	TestEqual(TEXT("Shotgun is shouldered (5 degree pellet spread)"), Hunter->GetAimState(), EPDAimState::Shouldered);
	TestEqual(TEXT("Shotgun fires as soon as it is ready"), CountShots(Shotgun), 1);
	Target->SetActorLocation(FVector(900, 0, 0));
	Combat->UpdateAttack(Target, true, 0.f, 3000.f);
	TestEqual(TEXT("Shotgun stays active inside the 8-10m band"), Combat->GetPhase(), EPDHunterAttackPhase::Shotgun);
	TestEqual(TEXT("Band movement does not re-equip or refill the shotgun"), Ammo(0), 5);
	Target->SetActorLocation(FVector(1000, 0, 0));

	// 누르고 있는 동안 공용 발사 반복이 0.8초마다 쏜다. 6발을 쓰면 놓고 재장전한 뒤 다시 쏜다.
	const float FirstShot = Shots.Last().Time;
	Advance(4.05f);
	TestEqual(TEXT("Six shotgun shots in 4 seconds at 0.8s"), CountShots(Shotgun), 6);
	// 발 시각은 첫 발 기준 0.8초 격자에 붙어 있어야 한다(밀림·누적 없음). 시험 월드는 0.1초 틱이고
	// 틱 밖에서 건 타이머가 다음 틱에 활성화되므로 개별 발은 격자보다 최대 두 틱 늦을 수 있다.
	bool bOnGrid = Shots.Num() == 6;
	for (int32 I = 0; I < Shots.Num(); ++I)
	{
		const float Delay = Shots[I].Time - (FirstShot + .8f * I);
		bOnGrid &= Delay > -.01f && Delay < .21f;
	}
	TestTrue(TEXT("Shots stay on the 0.8s grid (no rounding drift from AI updates)"), bOnGrid);
	TestTrue(TEXT("Five intervals take exactly 4.0s"), Shots.Num() == 6 && FMath::IsNearlyEqual(Shots[5].Time - FirstShot, 4.f, .01f));
	Advance(.4f);
	TestTrue(TEXT("Empty magazine reloads through the common API"), Ammo(0) > 0);
	TestEqual(TEXT("No shot while empty or reloading"), CountShots(Shotgun), 6);
	Advance(.5f);
	TestTrue(TEXT("Fires again after reload"), CountShots(Shotgun) >= 7);
	TestTrue(TEXT("Reload keeps the 0.8s spacing"), Shots.Num() >= 2 && Shots.Last().Time - Shots[Shots.Num() - 2].Time >= .8f - .01f);
	TestEqual(TEXT("Sniper ammo untouched by shotgun use"), Ammo(1), 2);
	TestTrue(TEXT("Shotgun never enters sniper phases"), !bSniperPhaseDuringShotgun);

	// 같은 표적이 10m를 넘으면 방아쇠를 놓고 스나이퍼 추적(전환 포함 1.5초)→고정 1초→발사.
	const int32 ShotgunAmmoBeforeSwitch = Ammo(0);
	const int32 ShotgunShotsBeforeSwitch = CountShots(Shotgun);
	Target->SetActorLocation(FVector(1000.5f, 0, 0));
	Advance(.1f);
	TestEqual(TEXT("Just over 10m picks the sniper slot"), Inventory->GetSelectedEquipmentSlot(), 1);
	TestEqual(TEXT("Sniper starts tracking"), Combat->GetPhase(), EPDHunterAttackPhase::Tracking);
	const float TrackingStart = World->GetTimeSeconds();
	const float TrackingEnd = Combat->GetPhaseEndServerTime();
	for (const float Distance : {1000.f, 900.f, 800.5f, 950.f})
	{
		Target->SetActorLocation(FVector(Distance, 0, 0));
		Combat->UpdateAttack(Target, true, 0.f, 3000.f);
		TestEqual(TEXT("Sniper stays selected above 8m"), Inventory->GetSelectedEquipmentSlot(), 1);
		TestEqual(TEXT("Band movement does not restart tracking"), Combat->GetPhaseEndServerTime(), TrackingEnd);
	}
	Target->SetActorLocation(FVector(1500, 0, 0));
	Advance(2.7f);
	TestEqual(TEXT("Sniper fires once after tracking and lock"), Ammo(1), 1);
	TestEqual(TEXT("Sniper shot starts recovery"), Combat->GetPhase(), EPDHunterAttackPhase::Recovery);
	TestTrue(TEXT("Sniper switch is inside the 1.5s tracking (shot ~2.5s after switch)"),
		CountShots(Sniper) == 1 && FMath::IsNearlyEqual(Shots.Last().Time - TrackingStart, 2.5f, .15f));
	TestEqual(TEXT("Released shotgun does not keep firing"), CountShots(Shotgun), ShotgunShotsBeforeSwitch);
	TestEqual(TEXT("Switching keeps the shotgun magazine"), Ammo(0), ShotgunAmmoBeforeSwitch);

	// 후딜(2.5초)은 반격 기회다. 표적이 샷건 거리로 들어와도 후딜 중에는 바꿔 쏘지 않는다.
	const float SniperShot = Shots.Last().Time;
	// 목표 시각을 넘지 않는 마지막 틱까지 진행한다.
	auto AdvanceTo = [&](const float Time) { while (World->GetTimeSeconds() + .1f <= Time + KINDA_SMALL_NUMBER) Advance(.1f); };
	Target->SetActorLocation(FVector(800, 0, 0));
	AdvanceTo(SniperShot + 2.35f);
	TestEqual(TEXT("No weapon switch during recovery"), Inventory->GetSelectedEquipmentSlot(), 1);
	TestEqual(TEXT("No shotgun shot during recovery"), CountShots(Shotgun), ShotgunShotsBeforeSwitch);
	AdvanceTo(SniperShot + 2.75f);
	TestEqual(TEXT("After recovery the near target gets the shotgun"), Inventory->GetSelectedEquipmentSlot(), 0);
	TestEqual(TEXT("Shotgun fires after recovery"), CountShots(Shotgun), ShotgunShotsBeforeSwitch + 1);
	TestEqual(TEXT("Round trip keeps both magazines"), Ammo(0), ShotgunAmmoBeforeSwitch - 1);
	TestEqual(TEXT("Round trip keeps the sniper magazine"), Ammo(1), 1);

	// 쏜 직후 스나이퍼로 갔다가 바로 돌아와도 새로 든 샷건이 0.8초 간격을 건너뛰지 않는다.
	const float LastShotgunShot = Shots.Last().Time;
	const APDWorldItemActor* ShotgunBeforeSwitch = Hunter->GetHeldItemComponent()->GetHeldItem();
	Target->SetActorLocation(FVector(1500, 0, 0));
	Advance(.1f);
	TestEqual(TEXT("Away again: sniper tracking"), Combat->GetPhase(), EPDHunterAttackPhase::Tracking);
	Target->SetActorLocation(FVector(800, 0, 0));
	Advance(.1f);
	TestEqual(TEXT("Back in range cancels tracking for the shotgun"), Inventory->GetSelectedEquipmentSlot(), 0);
	// 다시 든 샷건은 새 손 아이템이라 공용 발사 준비 시각이 비어 있다. 간격은 사냥꾼이 마지막 발 기준으로 지킨다.
	TestTrue(TEXT("Re-equip spawns a new held shotgun"), Hunter->GetHeldItemComponent()->GetHeldItem() != ShotgunBeforeSwitch);
	AdvanceTo(LastShotgunShot + .75f);
	TestEqual(TEXT("Re-equipped shotgun waits for the remaining interval"), CountShots(Shotgun, LastShotgunShot), 0);
	AdvanceTo(LastShotgunShot + .95f);
	TestEqual(TEXT("Then fires once"), CountShots(Shotgun, LastShotgunShot), 1);
	TestTrue(TEXT("Switch did not shorten the interval"), Shots.Last().Time - LastShotgunShot >= .8f - .01f);
	TestEqual(TEXT("Switching did not refill ammo"), Ammo(0), ShotgunAmmoBeforeSwitch - 2);

	// 시야를 잃으면 바로 놓는다.
	const int32 ShotsBeforeSightLoss = CountShots(Shotgun);
	Advance(2.f, false);
	TestEqual(TEXT("Sight loss releases the shotgun"), Combat->GetPhase(), EPDHunterAttackPhase::Idle);
	TestEqual(TEXT("No shotgun shot without sight"), CountShots(Shotgun), ShotsBeforeSightLoss);

	// 귀환 시작·레이드 종료에도 놓고 늦은 발사가 없다.
	Advance(.1f);
	TestEqual(TEXT("Reacquired shotgun"), Combat->GetPhase(), EPDHunterAttackPhase::Shotgun);
	Hunter->SetEncounterPhase(EPDBossEncounterPhase::Returning);
	Advance(.1f);
	const int32 ShotsAtReturn = CountShots(Shotgun);
	Advance(2.f);
	TestEqual(TEXT("Return start stops the attack"), Combat->GetPhase(), EPDHunterAttackPhase::Idle);
	TestEqual(TEXT("No shot after return start"), CountShots(Shotgun), ShotsAtReturn);
	Hunter->SetEncounterPhase(EPDBossEncounterPhase::Engaged);
	Advance(.1f);
	Hunter->EndBossRaid();
	const int32 ShotsAtRaidEnd = CountShots(Shotgun);
	TestEqual(TEXT("Raid end stops the shotgun"), Combat->GetPhase(), EPDHunterAttackPhase::Idle);
	Advance(2.f);
	TestEqual(TEXT("No shot after raid end"), CountShots(Shotgun), ShotsAtRaidEnd);
	return true;
}

/** 실제 사냥꾼 프리셋과 샷건 정의가 명세(10m 이하 샷건: 8펠릿×12, 관통 0, 반각 5도, 0.8초, 6발, 재장전 2.6초)와 맞는다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterWeaponAssetsTest, "PADO.AI.Hunter.WeaponAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterWeaponAssetsTest::RunTest(const FString& Parameters)
{
	const auto* Preset = LoadObject<UPDAIEquipmentPreset>(nullptr, TEXT("/Game/PADO/AI/BluePrints/DA/DA_Hunter.DA_Hunter"));
	if (!TestNotNull(TEXT("DA_Hunter"), Preset)) return false;
	const UPDItemDefinition* Shotgun = Preset->PrimaryWeapon;
	const auto* Fire = Shotgun ? Cast<UPDFireActionDefinition>(Shotgun->UseAction) : nullptr;
	const auto* Magazine = Shotgun ? Shotgun->FindTrait<UPDItemMagazineTrait>() : nullptr;
	if (!TestNotNull(TEXT("Hunter shotgun fire action"), Fire) || !TestNotNull(TEXT("Hunter shotgun magazine"), Magazine)) return false;
	TestEqual(TEXT("Hunter-only shotgun id"), Shotgun->ItemId.ToString(), FString(TEXT("Item.Id.Weapon.Hunter.Shotgun")));
	TestEqual(TEXT("Held trigger repeats"), Fire->FireMode, EPDFireMode::Automatic);
	TestEqual(TEXT("Shot interval"), Fire->ShotInterval, .8f);
	TestEqual(TEXT("Pellets"), Fire->PelletsPerShot, 8);
	TestEqual(TEXT("Capacity"), Magazine->Capacity, 6);
	TestTrue(TEXT("Reload 2.6s"), FMath::IsNearlyEqual(Magazine->GetReloadCompleteTime() / Magazine->ReloadSpeed, 2.6f, .05f));
	const auto* Trace = Cast<UPDAimLineTraceTargeting>(Fire->ActionTargeting);
	if (TestNotNull(TEXT("Pellet trace"), Trace))
	{
		TestEqual(TEXT("Shouldered pellet half angle"), Trace->ShoulderedSpreadHalfAngle, 5.f);
		// 이동해도 5도를 넘지 않는다. 실제 반각 계산은 PADO.AI.Hunter.ShotgunReach에서 정지·이동 상태로 확인한다.
		TestEqual(TEXT("No moving spread multiplier"), Trace->MovingSpreadMultiplier, 1.f);
		// AI의 샷건 선택 거리(액터 사이 10m)와 실제 산탄이 날아가는 거리(시점에서 10m)는 따로 정한다.
		TestEqual(TEXT("Pellet trace distance 10m"), Trace->TraceDistance, 1000.f);
	}
	TestEqual(TEXT("AI shotgun selection range 10m"), GetDefault<UPDHunterCombatComponent>()->ShotgunRange, 1000.f);
	float PelletDamage = 0.f;
	for (const auto& Hook : Fire->ActionHooks)
		for (const UPDActionFragment* Fragment : Hook.Fragments)
			if (const auto* Effect = Cast<UPDApplyGameplayEffectFragment>(Fragment))
				for (const auto& Value : Effect->EffectRecipe.SetByCallers)
					if (Value.DataTag == TAG_PD_Data_Damage) PelletDamage = Value.Magnitude;
	TestEqual(TEXT("Pellet base damage"), PelletDamage, 12.f);
	// 시작 장전 탄종과 예비탄이 같아야 공용 재장전(같은 탄종만 채움)이 이어진다.
	const auto* Basic = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/Ammo/DA_Item_Ammo_Shotgun_Basic.DA_Item_Ammo_Shotgun_Basic"));
	const auto* AmmoTrait = Basic ? Basic->FindTrait<UPDItemAmmoTrait>() : nullptr;
	if (!TestNotNull(TEXT("Shotgun basic ammo"), AmmoTrait)) return false;
	TestEqual(TEXT("Starting load is basic ammo"), Magazine->StartingAmmoItemId, Basic->ItemId);
	TestEqual(TEXT("Basic ammo multiplier"), AmmoTrait->DamageMultiplier, 1.f);
	TestEqual(TEXT("Basic ammo penetration"), AmmoTrait->Penetration, 0);
	bool bReservesBasic = false, bReservesOtherShotgunAmmo = false;
	for (const auto& Item : Preset->StartingItems)
	{
		const auto* Trait = Item.Definition ? Item.Definition->FindTrait<UPDItemAmmoTrait>() : nullptr;
		if (!Trait || Trait->Caliber != Magazine->Caliber) continue;
		(Item.Definition == Basic ? bReservesBasic : bReservesOtherShotgunAmmo) = true;
	}
	TestTrue(TEXT("Shotgun reserves are basic ammo"), bReservesBasic && !bReservesOtherShotgunAmmo);
	TestTrue(TEXT("Secondary weapon is the hunter sniper"), Preset->SecondaryWeapon != nullptr);
	return true;
}

/**
 * 실제 사냥꾼 샷건 정의의 산탄 추적(공용 UPDAimLineTraceTargeting::GatherTargets)으로 도달 거리와 퍼짐을 확인한다.
 * 피해 Fragment는 이 수집 결과의 대상에만 적용되므로, 대상이 없으면 산탄 피해도 없다.
 * 한계: 대상은 Pawn 형식의 상자다. 플레이어 메시·부위 판정과 GA 발 묶음·서버 처리는 거치지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterShotgunReachTest, "PADO.AI.Hunter.ShotgunReach",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterShotgunReachTest::RunTest(const FString& Parameters)
{
	auto* Shotgun = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/AI/Hunter/DA_Item_HunterShotgun.DA_Item_HunterShotgun"));
	auto* Basic = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/Ammo/DA_Item_Ammo_Shotgun_Basic.DA_Item_Ammo_Shotgun_Basic"));
	const auto* Shared = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/DA_Item_Shotgun.DA_Item_Shotgun"));
	const auto* Fire = Shotgun ? Cast<UPDFireActionDefinition>(Shotgun->UseAction) : nullptr;
	const auto* Trace = Fire ? Cast<UPDAimLineTraceTargeting>(Fire->ActionTargeting) : nullptr;
	const auto* SharedFire = Shared ? Cast<UPDFireActionDefinition>(Shared->UseAction) : nullptr;
	const auto* SharedTrace = SharedFire ? Cast<UPDAimLineTraceTargeting>(SharedFire->ActionTargeting) : nullptr;
	if (!TestNotNull(TEXT("Hunter shotgun trace"), Trace) || !TestNotNull(TEXT("Shotgun basic ammo"), Basic)
		|| !TestNotNull(TEXT("Shared shotgun trace"), SharedTrace)) return false;

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Hunter = World->SpawnActorDeferred<APDHunter>(APDHunter::StaticClass(), FTransform());
	Hunter->AutoPossessAI = EAutoPossessAI::Disabled;
	Hunter->FinishSpawning(FTransform());
	World->SpawnActor<AAIController>()->Possess(Hunter);
	if (!TestTrue(TEXT("Test hand attachment"), PDCharacterTestUtils::ConfigureHolderSocket(Hunter))) return false;
	// 실제 샷건 정의는 손 소켓 대신 Socket_Shotgun에 붙는다. 시험 손 메시에 같은 이름의 소켓을 더한다.
	if (auto* Hand = Cast<UStaticMeshComponent>(Hunter->GetHeldItemComponent()->GetAttachmentComponentForItem(nullptr)))
	{
		auto* Socket = NewObject<UStaticMeshSocket>(Hand->GetStaticMesh());
		Socket->SocketName = Shotgun->Presentation.HolderSocketNameOverride;
		Hand->GetStaticMesh()->Sockets.Add(Socket);
	}
	Hunter->InitializeAbilitySystem(Cast<UPDAbilitySystemComponent>(Hunter->GetAbilitySystemComponent()), Hunter);
	Hunter->DispatchBeginPlay();
	Hunter->InitializeForRaid(1);
	Hunter->SetEncounterPhase(EPDBossEncounterPhase::Engaged);
	auto* Inventory = Hunter->GetInventoryComponent();
	auto* Catalog = NewObject<UPDItemCatalog>(); FString Error;
	if (!TestTrue(*Error, Catalog->Initialize({Shotgun, Basic}, Error))) return false;
	Inventory->SetCatalogOverride(Catalog);
	auto Snapshot = Inventory->MakeSnapshot();
	auto& Entry = Snapshot.Equipment.AddDefaulted_GetRef();
	Entry.SlotIndex = 0;
	Entry.Item = FPDItemInstance::MakeNew(Shotgun->ItemId, 1);
	Entry.Item.LoadedAmmo = 6;
	Entry.Item.LoadedAmmoItemId = Basic->ItemId;
	if (!TestTrue(*Error, Inventory->ServerApplySnapshot(Snapshot, Error))) return false;

	// 산탄이 맞힐 수 있는 Pawn 형식의 대상(가로 1m, 높이 2m).
	auto* Target = World->SpawnActor<AActor>();
	auto* Box = NewObject<UBoxComponent>(Target, TEXT("Body"));
	Box->SetBoxExtent(FVector(50, 50, 100));
	Box->SetCollisionObjectType(ECC_Pawn);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Target->SetRootComponent(Box);
	Box->RegisterComponent();
	// 샷건으로 바꾸는 거리(ShotgunEquipRange) 안에서 샷건 단계에 들어간다. 산탄 도달 거리는 아래에서 9m·15m로 따로 본다.
	auto* Combat = Hunter->GetCombatComponent();
	Target->SetActorLocation(FVector(Combat->ShotgunEquipRange - 100.f, 0, 0));

	// 사냥꾼이 샷건 단계(견착)일 때의 실제 반각.
	Combat->UpdateAttack(Target, true, 0.f, 3000.f);
	TestEqual(TEXT("Hunter is in the shotgun phase"), Combat->GetPhase(), EPDHunterAttackPhase::Shotgun);
	Target->SetActorLocation(FVector(900, 0, 0));
	TestEqual(TEXT("Stationary pellet half angle"), Trace->GetSpreadHalfAngleDegrees(Hunter), 5.f);
	Hunter->GetCharacterMovement()->Velocity = FVector(400, 0, 0);
	TestEqual(TEXT("Moving pellet half angle stays 5"), Trace->GetSpreadHalfAngleDegrees(Hunter), 5.f);
	TestEqual(TEXT("Shared shotgun still doubles while moving"), SharedTrace->GetSpreadHalfAngleDegrees(Hunter), 10.f);
	Hunter->GetCharacterMovement()->Velocity = FVector::ZeroVector;

	FPDActionTargetingContext Shot;
	Shot.SourceActor = Hunter;
	auto CountHits = [&](const int32 Pellets, float& OutFarthestEnd)
	{
		int32 Hits = 0;
		OutFarthestEnd = 0.f;
		for (int32 I = 0; I < Pellets; ++I)
		{
			FPDActionTargetingResult Result;
			Trace->GatherTargets(Shot, Result);
			for (const FPDActionTarget& Hit : Result.Targets) Hits += Hit.Actor == Target;
			if (Result.bHasShotResult)
				OutFarthestEnd = FMath::Max(OutFarthestEnd, FVector::Dist(Result.ShotResult.TraceStart, Result.ShotResult.TraceEnd));
		}
		return Hits;
	};
	float FarthestEnd = 0.f;
	TestTrue(TEXT("Pellets reach a target at 9m"), CountHits(40, FarthestEnd) > 0);
	Target->SetActorLocation(FVector(1500, 0, 0));
	TestEqual(TEXT("No pellet reaches a target at 15m"), CountHits(40, FarthestEnd), 0);
	TestTrue(TEXT("Pellet trace ends within 10m"), FarthestEnd > 0.f && FarthestEnd <= 1000.f + 1.f);
	return true;
}

/**
 * 덫 반응 사격: 차례가 된 덫의 플레이어를 머리 위치로 고정하고, 고정 중 그 속박이 먼저 풀리면 쏘지 않고 취소한다.
 * 한계: 덫 효과(속박 GE)와 발동 판정은 쓰지 않고 붙잡은 플레이어만 바꾼다. 컨트롤러가 없어 우선 표적 전환은 일어나지 않는다
 * (표적 선정과의 순서는 PADO.AI.Hunter.TargetPriority에서 확인한다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterTrapShotTest, "PADO.AI.Hunter.TrapShot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterTrapShotTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Hunter = World->SpawnActorDeferred<APDHunter>(APDHunter::StaticClass(), FTransform());
	Hunter->AutoPossessAI = EAutoPossessAI::Disabled;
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
	Entry.SlotIndex = Combat->SniperSlot;
	Entry.Item = FPDItemInstance::MakeNew(Definition->ItemId, 1);
	Entry.Item.LoadedAmmo = 2;
	if (!TestTrue(*Error, Inventory->ServerApplySnapshot(Snapshot, Error))) return false;

	// 스나이퍼 거리(샷건 전환 거리 밖)의 플레이어 둘. 덫 두 개가 차례로 붙잡는다.
	ATPSCharacterBase* PlayerA = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(1500, 0, 0));
	ATPSCharacterBase* PlayerB = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(1500, 300, 0));
	APDHunterTrap* TrapA = World->SpawnActor<APDHunterTrap>();
	APDHunterTrap* TrapB = World->SpawnActor<APDHunterTrap>();
	if (!TestTrue(TEXT("Trap test actors"), PlayerA && PlayerB && TrapA && TrapB)) return false;
	ON_SCOPE_EXIT { if (IsValid(TrapA)) TrapA->CapturedPlayer = nullptr; if (IsValid(TrapB)) TrapB->CapturedPlayer = nullptr; };
	auto Ammo = [&] { FPDItemInstance Item; Inventory->GetEquippedItem(Combat->SniperSlot, Item); return Item.LoadedAmmo; };
	auto Advance = [&](AActor* Target, const float Seconds)
	{
		for (int32 I = 0; I < FMath::RoundToInt(Seconds * 10.f); ++I)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_TimeOnly, .1f);
			Combat->UpdateAttack(Target, true, .1f, 3000.f);
		}
	};

	TrapA->CapturedPlayer = PlayerA;
	Combat->QueueTrapShot(*TrapA);
	TrapB->CapturedPlayer = PlayerB;
	Combat->QueueTrapShot(*TrapB);
	TestTrue(TEXT("First triggered trap is processed first"), Combat->GetTrapShotTarget() == PlayerA);
	TestFalse(TEXT("No normal attack may pause for a throw while a trap shot waits"), Combat->CanPauseForThrow());
	// 차례가 아닌 표적으로는 덫 고정을 시작하지 않는다.
	Combat->UpdateAttack(PlayerB, true, 0.f, 3000.f);
	TestTrue(TEXT("Second trap waits for its turn"), Combat->GetPhase() != EPDHunterAttackPhase::Locked);
	Combat->StopAttack();
	Combat->UpdateAttack(PlayerA, true, 0.f, 3000.f);
	TestEqual(TEXT("Trap shot locks without tracking"), Combat->GetPhase(), EPDHunterAttackPhase::Locked);
	TestTrue(TEXT("Locked trap shot keeps its target"), Combat->HasTrapShotFor(*PlayerA));
	TestTrue(TEXT("Next trap waits behind the locked one"), Combat->GetTrapShotTarget() == PlayerA);

	// 고정 중 이 덫의 속박이 먼저 풀리면 쏘지 않고 취소한다. 일반 공격 규칙은 처음부터(추적) 다시 시작한다.
	TrapA->CapturedPlayer = nullptr;
	Advance(PlayerA, .1f);
	TestFalse(TEXT("Early release cancels the trap lock"), Combat->HasTrapShotFor(*PlayerA));
	TestTrue(TEXT("Cancelled trap lock does not stay locked"), Combat->GetPhase() != EPDHunterAttackPhase::Locked);
	Advance(PlayerA, .9f);
	TestEqual(TEXT("Released trap shot never fires"), Ammo(), 2);
	TestTrue(TEXT("Released request is skipped and the next trap is next"), Combat->GetTrapShotTarget() == PlayerB);

	// 후딜 중이어도 덫 반응은 기다리지 않는다(속박된 표적은 반격할 수 없다).
	Combat->StopAttack();
	Combat->Phase = EPDHunterAttackPhase::Recovery;
	Combat->PhaseEndServerTime = Combat->RecoveryEndServerTime = Combat->ServerTime() + 100.f;
	Advance(PlayerB, .1f);
	TestTrue(TEXT("Trap shot does not wait for recovery"), Combat->bTrapShot && Combat->GetPhase() == EPDHunterAttackPhase::Locked);
	TrapB->CapturedPlayer = nullptr;
	Advance(PlayerB, .1f);

	// 아직 쏘지 않은 일반 고정은 같은 표적의 덫 발동이 취소하고 덫 고정으로 바꾼다.
	Combat->StopAttack();
	Combat->PhaseEndServerTime = Combat->RecoveryEndServerTime = 0.f;
	Combat->AttackTarget = PlayerA;
	Combat->Phase = EPDHunterAttackPhase::Locked;
	Combat->PhaseEndServerTime = Combat->ServerTime() + 100.f;
	TrapA->CapturedPlayer = PlayerA;
	Combat->QueueTrapShot(*TrapA);
	TestTrue(TEXT("Normal lock yields to a waiting trap"), Combat->IsLockYieldingToTrap());
	Advance(PlayerA, .1f);
	TestTrue(TEXT("Trap lock replaces the normal lock"), Combat->bTrapShot && Combat->HasTrapShotFor(*PlayerA));
	TestTrue(TEXT("Trap lock fires within the trap lock time"), Combat->PhaseEndServerTime <= Combat->ServerTime() + Combat->TrapLockSeconds + .01f);
	return true;
}

/**
 * 샷건 교전 한도: 6발(탄창 1개)을 쏘면 방아쇠를 놓고 이탈 신호를 한 번 낸다. 이후 3초 동안은 가까워도 스나이퍼를 쓰고,
 * 금지가 끝나면 다시 샷건을 쓴다. 시간 한도(여기서는 2초로 줄여 확인)에 먼저 닿아도 같다. 표적이 없으면 교전 기록을 지운다.
 * 한계: 공격 컴포넌트만 돌린다. 이탈 이동(NavMesh 경로·1.3배 속도)은 시험 월드에 NavMesh가 없어 PIE로 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterShotgunBurstTest, "PADO.AI.Hunter.ShotgunBurst",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterShotgunBurstTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Hunter = World->SpawnActorDeferred<APDHunter>(APDHunter::StaticClass(), FTransform());
	Hunter->AutoPossessAI = EAutoPossessAI::Disabled;
	Hunter->FinishSpawning(FTransform());
	World->SpawnActor<AAIController>()->Possess(Hunter);
	if (!TestTrue(TEXT("Test hand attachment"), PDCharacterTestUtils::ConfigureHolderSocket(Hunter))) return false;
	Hunter->InitializeAbilitySystem(Cast<UPDAbilitySystemComponent>(Hunter->GetAbilitySystemComponent()), Hunter);
	Hunter->DispatchBeginPlay();
	Hunter->InitializeForRaid(1);
	Hunter->SetEncounterPhase(EPDBossEncounterPhase::Engaged);
	auto* Combat = Hunter->GetCombatComponent();
	auto* Inventory = Hunter->GetInventoryComponent();
	auto MakeWeapon = [&](const FGameplayTag ItemId, const int32 Capacity, const EPDFireMode Mode, const float Interval)
	{
		auto* Definition = PDItemTestUtils::MakeHeldItemDefinition(World, Capacity);
		Definition->ItemId = ItemId;
		auto* Fire = NewObject<UPDFireActionDefinition>(Definition);
		Fire->FireMode = Mode;
		Fire->ShotInterval = Interval;
		Fire->ActionTargeting = NewObject<UPDSelfTargeting>(Fire);
		auto& Hook = Fire->ActionHooks.AddDefaulted_GetRef();
		Hook.HookTag = TAG_PD_ActionHook_OnExecuteStart;
		Hook.Fragments.Add(NewObject<UPDConsumeMagazineAmmoFragment>(Fire));
		Definition->UseAction = Fire;
		return Definition;
	};
	// 실제 사냥꾼 샷건처럼 6발 탄창을 0.8초마다 쏜다. 스나이퍼는 탄을 넉넉히 넣는다.
	auto* Shotgun = MakeWeapon(TAG_PD_Item_Id_Weapon_AssaultRifle, 6, EPDFireMode::Automatic, .8f);
	auto* Sniper = MakeWeapon(TAG_PD_Item_Id_Weapon_SniperRifle, 10, EPDFireMode::SemiAutomatic, .1f);
	auto* Catalog = NewObject<UPDItemCatalog>(); FString Error;
	if (!TestTrue(*Error, Catalog->Initialize({Shotgun, Sniper}, Error))) return false;
	Inventory->SetCatalogOverride(Catalog);
	auto Snapshot = Inventory->MakeSnapshot();
	auto AddEquipment = [&](const int32 Slot, const UPDItemDefinition& Definition, const int32 Loaded)
	{
		auto& Entry = Snapshot.Equipment.AddDefaulted_GetRef();
		Entry.SlotIndex = Slot;
		Entry.Item = FPDItemInstance::MakeNew(Definition.ItemId, 1);
		Entry.Item.LoadedAmmo = Loaded;
	};
	AddEquipment(0, *Shotgun, 6);
	AddEquipment(1, *Sniper, 10);
	if (!TestTrue(*Error, Inventory->ServerApplySnapshot(Snapshot, Error))) return false;
	auto* Target = World->SpawnActor<AActor>();
	auto* Root = NewObject<USceneComponent>(Target);
	Target->SetRootComponent(Root); Root->RegisterComponent();
	Target->SetActorLocation(FVector(600, 0, 0));

	int32 ShotgunShots = 0;
	const FDelegateHandle ShotHandle = Hunter->GetHeldItemComponent()->OnLocalShotFired.AddLambda(
		[&](APDWorldItemActor* Item) { ShotgunShots += Item->GetItemDefinition() == Shotgun; });
	ON_SCOPE_EXIT { Hunter->GetHeldItemComponent()->OnLocalShotFired.Remove(ShotHandle); };
	auto Now = [World] { return static_cast<float>(World->GetTimeSeconds()); };
	int32 EndSignals = 0;
	auto Advance = [&](const float Seconds)
	{
		for (int32 I = 0; I < FMath::RoundToInt(Seconds * 10.f); ++I)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_TimeOnly, .1f);
			World->GetTimerManager().Tick(.1f);
			Combat->UpdateAttack(Target, true, .1f, 3000.f);
			// 컨트롤러처럼 판단마다 종료 신호를 가져간다.
			EndSignals += Combat->ConsumeShotgunBurstEnded();
		}
	};
	// 서버 시각 0을 피해서 시작한다.
	Advance(.5f);
	Inventory->ServerSelectEquipmentSlot(0);

	// 1) 발 수 한도: 6발을 쏘면 다음 판단에서 놓고 신호를 한 번 낸다.
	Advance(.1f);
	TestEqual(TEXT("Shotgun engages at 6m"), Combat->GetPhase(), EPDHunterAttackPhase::Shotgun);
	for (int32 I = 0; I < 60 && EndSignals == 0; ++I) Advance(.1f);
	TestEqual(TEXT("Burst ends after six shots"), ShotgunShots, 6);
	TestEqual(TEXT("Burst end signals once"), EndSignals, 1);
	TestFalse(TEXT("Trigger released at the burst end"), Combat->bTriggerHeld);
	TestTrue(TEXT("Shotgun is locked out after the burst"), Combat->IsShotgunLockedOut());
	const float BurstEnd = Now();

	// 2) 재교전 금지(3초): 6m여도 스나이퍼를 쓰고 샷건을 쏘지 않는다. 신호는 다시 나지 않는다.
	Advance(1.0f);
	TestEqual(TEXT("Sniper is selected during the lockout"), Inventory->GetSelectedEquipmentSlot(), 1);
	TestTrue(TEXT("Sniper attack runs during the lockout"), Combat->GetPhase() != EPDHunterAttackPhase::Shotgun
		&& Combat->GetPhase() != EPDHunterAttackPhase::Idle);
	while (Now() + .1f <= BurstEnd + Combat->ShotgunLockoutSeconds - .05f) Advance(.1f);
	TestEqual(TEXT("No shotgun shot during the lockout"), ShotgunShots, 6);
	TestEqual(TEXT("No new end signal during the lockout"), EndSignals, 1);

	// 3) 금지가 끝나면(스나이퍼 후딜이 남아 있으면 그 뒤) 다시 샷건을 쓴다. 시간 한도를 2초로 줄여 먼저 닿게 한다.
	Combat->ShotgunBurstSeconds = 2.f;
	for (int32 I = 0; I < 60 && Combat->GetPhase() != EPDHunterAttackPhase::Shotgun; ++I) Advance(.1f);
	TestFalse(TEXT("Lockout is over"), Combat->IsShotgunLockedOut());
	TestEqual(TEXT("Shotgun again after the lockout"), Combat->GetPhase(), EPDHunterAttackPhase::Shotgun);
	const float SecondBurstStart = Now();
	const int32 ShotsBeforeSecond = ShotgunShots;
	for (int32 I = 0; I < 40 && EndSignals == 1; ++I) Advance(.1f);
	TestEqual(TEXT("Time limit ends the second burst"), EndSignals, 2);
	TestTrue(TEXT("Time limit hits at about 2 seconds"), FMath::IsNearlyEqual(Now() - SecondBurstStart, 2.f, .25f));
	TestTrue(TEXT("Time-limited burst fired fewer than six shots"), ShotgunShots - ShotsBeforeSecond < 6);

	// 4) 표적이 없으면 교전 기록을 지운다(다음 교전은 새로 센다).
	Combat->UpdateAttack(nullptr, false, 0.f, 3000.f);
	TestFalse(TEXT("No target clears the burst"), Combat->bShotgunBurstActive);
	TestFalse(TEXT("No target clears a pending signal"), Combat->ConsumeShotgunBurstEnded());
	return true;
}

/**
 * 넣어 둔 무기 자동 장전: 손에 없는 빈 무기는 HolsteredReloadSeconds 뒤 동작 없이 가득 찬다. 손에 든 빈 무기는
 * 이 규칙으로 채우지 않는다. 꺼냈다 다시 넣으면 처음부터 센다.
 * 한계: 인벤토리 탄을 쓰지 않는 시험 무기만 본다(실제 사냥꾼 무기의 탄 규격은 PIE로 확인).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterHolsteredReloadTest, "PADO.AI.Hunter.HolsteredReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterHolsteredReloadTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Hunter = World->SpawnActorDeferred<APDHunter>(APDHunter::StaticClass(), FTransform());
	Hunter->AutoPossessAI = EAutoPossessAI::Disabled;
	Hunter->FinishSpawning(FTransform());
	World->SpawnActor<AAIController>()->Possess(Hunter);
	if (!TestTrue(TEXT("Test hand attachment"), PDCharacterTestUtils::ConfigureHolderSocket(Hunter))) return false;
	Hunter->InitializeAbilitySystem(Cast<UPDAbilitySystemComponent>(Hunter->GetAbilitySystemComponent()), Hunter);
	Hunter->DispatchBeginPlay();
	Hunter->InitializeForRaid(1);
	auto* Combat = Hunter->GetCombatComponent();
	auto* Inventory = Hunter->GetInventoryComponent();
	auto MakeWeapon = [&](const FGameplayTag ItemId, const int32 Capacity)
	{
		auto* Definition = PDItemTestUtils::MakeHeldItemDefinition(World, Capacity);
		Definition->ItemId = ItemId;
		return Definition;
	};
	auto* Shotgun = MakeWeapon(TAG_PD_Item_Id_Weapon_AssaultRifle, 6);
	auto* Sniper = MakeWeapon(TAG_PD_Item_Id_Weapon_SniperRifle, 5);
	auto* Catalog = NewObject<UPDItemCatalog>(); FString Error;
	if (!TestTrue(*Error, Catalog->Initialize({Shotgun, Sniper}, Error))) return false;
	Inventory->SetCatalogOverride(Catalog);
	auto Snapshot = Inventory->MakeSnapshot();
	auto AddEquipment = [&](const int32 Slot, const UPDItemDefinition& Definition)
	{
		auto& Entry = Snapshot.Equipment.AddDefaulted_GetRef();
		Entry.SlotIndex = Slot;
		Entry.Item = FPDItemInstance::MakeNew(Definition.ItemId, 1);
		Entry.Item.LoadedAmmo = 0;
	};
	AddEquipment(Combat->ShotgunSlot, *Shotgun);
	AddEquipment(Combat->SniperSlot, *Sniper);
	if (!TestTrue(*Error, Inventory->ServerApplySnapshot(Snapshot, Error))) return false;
	auto Loaded = [&](const int32 Slot)
	{
		FPDItemInstance Item;
		return Inventory->GetEquippedItem(Slot, Item) ? Item.LoadedAmmo : -1;
	};
	auto Advance = [&](const float Seconds)
	{
		for (int32 I = 0; I < FMath::RoundToInt(Seconds * 10.f); ++I)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_TimeOnly, .1f);
			World->GetTimerManager().Tick(.1f);
			Combat->UpdateAttack(nullptr, false, .1f, 3000.f);
		}
	};
	Combat->HolsteredReloadSeconds = 2.f;
	Inventory->ServerSelectEquipmentSlot(Combat->SniperSlot);
	Advance(.5f);
	TestEqual(TEXT("Held empty sniper is not auto-filled"), Loaded(Combat->SniperSlot), 0);

	// 넣어 둔 빈 샷건: 2초가 되기 전에는 비어 있고, 지나면 가득 찬다.
	Advance(1.2f);
	TestEqual(TEXT("Holstered shotgun waits for the refill time"), Loaded(Combat->ShotgunSlot), 0);
	Advance(.6f);
	TestEqual(TEXT("Holstered shotgun is refilled"), Loaded(Combat->ShotgunSlot), 6);
	TestEqual(TEXT("Held sniper is still empty"), Loaded(Combat->SniperSlot), 0);

	// 빈 스나이퍼를 넣으면 그때부터 센다.
	Inventory->ServerSelectEquipmentSlot(Combat->ShotgunSlot);
	Advance(1.5f);
	TestEqual(TEXT("Holstered sniper waits for the refill time"), Loaded(Combat->SniperSlot), 0);
	Advance(.8f);
	TestEqual(TEXT("Holstered sniper is refilled"), Loaded(Combat->SniperSlot), 5);
	return true;
}

/**
 * 발밑 덫: 투척 쿨타임과 무관하게 발밑에 1개를 놓는다. 가까운 덫이 있으면 놓지 않고, 상한에서는 가장 오래된 미발동 활성 덫만
 * 교체하며(없으면 놓지 않음), 착지 실패가 투척 재시도(쿨타임 반환)에 세지 않는다.
 * 한계: 월드는 시간만 흐르므로 덫은 비행 상태로 남는다. 실제 착지·활성화와 이탈 중 호출은 PIE로 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterTrapDropTest, "PADO.AI.Hunter.TrapDrop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterTrapDropTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Hunter = World->SpawnActorDeferred<APDHunter>(APDHunter::StaticClass(), FTransform());
	Hunter->AutoPossessAI = EAutoPossessAI::Disabled;
	Hunter->FinishSpawning(FTransform());
	World->SpawnActor<AAIController>()->Possess(Hunter);
	Hunter->DispatchBeginPlay();
	Hunter->InitializeForRaid(1);
	Hunter->SetEncounterPhase(EPDBossEncounterPhase::Engaged);
	UPDHunterTrapComponent* Traps = Hunter->GetTrapComponent();
	Traps->TrapQuery = nullptr;
	const int32 Limit = Traps->GetTrapLimit();

	// 투척 쿨타임 중이어도 놓는다. 쿨타임은 바꾸지 않는다.
	Traps->NextThrowTime = World->GetTimeSeconds() + 100.0f;
	const float Cooldown = Traps->NextThrowTime;
	TestTrue(TEXT("Drop ignores the throw cooldown"), Traps->DropTrapAtFeet());
	TestEqual(TEXT("Drop does not change the throw cooldown"), Traps->NextThrowTime, Cooldown);
	TestEqual(TEXT("Dropped trap is counted"), Traps->CountTraps(), 1);
	APDHunterTrap* First = Traps->Traps[0].Get();

	// 같은 자리에서는 다시 놓지 않는다.
	TestFalse(TEXT("No drop on top of another trap"), Traps->DropTrapAtFeet());

	// 발밑 덫의 착지 실패는 투척 재시도에 세지 않는다.
	Traps->NotifyTrapLanded(*First, false, FVector::ZeroVector);
	TestEqual(TEXT("Dropped landing failure keeps the cooldown"), Traps->NextThrowTime, Cooldown);
	TestEqual(TEXT("Dropped landing failure is not a throw failure"), Traps->ConsecutiveLandingFailures, 0);
	TestTrue(TEXT("Dropped landing failure marks no failed spot"), Traps->FailedSpots.IsEmpty());

	// 상한: 비행 중인 덫만 있으면 교체하지 않고 놓지 않는다.
	auto MoveAway = [&](const float X) { Hunter->SetActorLocation(FVector(X, 0, 0)); };
	for (int32 I = Traps->CountTraps(); I < Limit; ++I)
	{
		MoveAway(1000.0f * (I + 1));
		Traps->DropTrapAtFeet();
	}
	TestEqual(TEXT("Traps reach the limit"), Traps->CountTraps(), Limit);
	MoveAway(-5000.0f);
	TestFalse(TEXT("No drop at the limit without an armed trap"), Traps->DropTrapAtFeet());
	// 가장 오래된 활성 덫이 있으면 그 덫을 교체한다.
	First->State = EPDHunterTrapState::Armed;
	TestTrue(TEXT("Drop at the limit replaces the oldest armed trap"), Traps->DropTrapAtFeet());
	TestTrue(TEXT("Oldest armed trap is removed"), !IsValid(First) || First->IsActorBeingDestroyed());
	TestEqual(TEXT("Count stays at the limit"), Traps->CountTraps(), Limit);
	return true;
}

/**
 * 덫 투척 상한과 교체: 시작 인원별 상한(4/6/8/10), 실제 생성만 쿨타임 갱신, 상한에서는 가장 오래된 미발동 활성 덫만 교체
 * (비행·활성화 대기·속박 중인 덫은 보호, 교체할 덫이 없으면 보류), 놓는 순간 교체 대상이 사라지면 생성·제거·쿨타임 모두 없음,
 * 놓기 전 취소는 생성으로 세지 않음, 레이드 종료 정리.
 * 한계: EQS는 실행하지 않고(시험 월드에 NavMesh·EQS 관리자가 없다) 조회 결과를 직접 넣는다. 월드는 시간만 흐르므로
 * 덫은 비행 상태로 남고, 활성·속박 상태는 직접 지정한다. 실제 착지·활성화·발동과 교체 연출은 PIE로 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterTrapThrowTest, "PADO.AI.Hunter.TrapThrow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterTrapThrowTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto SpawnHunter = [World](const int32 PlayerCount)
	{
		auto* Hunter = World->SpawnActorDeferred<APDHunter>(APDHunter::StaticClass(), FTransform());
		Hunter->AutoPossessAI = EAutoPossessAI::Disabled;
		Hunter->FinishSpawning(FTransform());
		World->SpawnActor<AAIController>()->Possess(Hunter);
		Hunter->DispatchBeginPlay();
		Hunter->InitializeForRaid(PlayerCount);
		return Hunter;
	};
	const int32 ExpectedLimits[] = {4, 6, 8, 10};
	for (int32 Count = 1; Count <= 4; ++Count)
	{
		APDHunter* Sample = SpawnHunter(Count);
		TestEqual(FString::Printf(TEXT("%d-player trap limit"), Count), Sample->GetTrapComponent()->GetTrapLimit(), ExpectedLimits[Count - 1]);
		Sample->Destroy();
	}

	APDHunter* Hunter = SpawnHunter(1);
	Hunter->SetEncounterPhase(EPDBossEncounterPhase::Engaged);
	UPDHunterTrapComponent* Traps = Hunter->GetTrapComponent();
	// 시험 월드에는 EQS 관리자가 없다. 실제 조회 대신 아래에서 후보를 직접 넣는다.
	Traps->TrapQuery = nullptr;
	// 사냥꾼 발밑(캡슐 중심 아래 1m)의 바닥. 투척 경로 예측이 여기에 닿는다.
	AActor* Floor = World->SpawnActor<AActor>();
	auto* Box = NewObject<UBoxComponent>(Floor, TEXT("Floor"));
	Box->SetBoxExtent(FVector(3000, 3000, 50));
	Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Floor->SetRootComponent(Box);
	Box->RegisterComponent();
	Floor->SetActorLocation(FVector(0, 0, -150));
	ATPSCharacterBase* Player = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(1500, 0, -10));
	if (!TestTrue(TEXT("Trap throw test actors"), Floor && Player)) return false;

	// 판단마다 EQS가 같은 후보를 돌려준 것처럼 넣는다(사냥꾼 둘레 6m 바닥).
	const TArray<FVector> Candidates = {FVector(600, 0, -100), FVector(0, 600, -100), FVector(-600, 0, -100), FVector(0, -600, -100)};
	auto Now = [World] { return static_cast<float>(World->GetTimeSeconds()); };
	auto Step = [&](const bool bOffer)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_TimeOnly, .1f);
		if (bOffer)
		{
			Traps->QueryTarget = Player;
			Traps->QueryLocations = Candidates;
		}
		Traps->UpdateThrow(Player);
	};
	// 투척이 시작될 때까지(최대 Seconds) 진행한다. 시작했으면 참.
	auto RunUntilThrow = [&](const float Seconds)
	{
		for (int32 I = 0; I < FMath::RoundToInt(Seconds * 10.f); ++I)
		{
			Step(true);
			if (Traps->IsThrowing()) return true;
		}
		return false;
	};
	// 시작한 투척을 끝까지(0.8초) 진행한다.
	auto FinishThrow = [&] { for (int32 I = 0; I < 10 && Traps->IsThrowing(); ++I) Step(false); };
	auto Count = [&] { return Traps->CountTraps(); };
	// 생성 순서대로 남은 덫.
	auto Live = [&]
	{
		TArray<APDHunterTrap*> Result;
		for (const TWeakObjectPtr<APDHunterTrap>& Trap : Traps->Traps) if (Trap.IsValid()) Result.Add(Trap.Get());
		return Result;
	};

	// 첫 투척은 교전 판단 시작 8초 뒤. 실제 생성만 쿨타임을 새로 센다.
	TestFalse(TEXT("No throw during the first delay"), RunUntilThrow(7.8f));
	TestTrue(TEXT("First throw after the delay"), RunUntilThrow(0.5f));
	const float BeforeRelease = Traps->NextThrowTime;
	FinishThrow();
	TestEqual(TEXT("Released trap is spawned"), Count(), 1);
	TestTrue(TEXT("Only a real spawn restarts the cooldown"), Traps->NextThrowTime > BeforeRelease && Traps->NextThrowTime > Now() + 7.0f);
	TestFalse(TEXT("No throw during cooldown"), RunUntilThrow(6.5f));
	for (int32 Expected = 2; Expected <= 4; ++Expected)
	{
		if (!TestTrue(FString::Printf(TEXT("Throw %d before the limit"), Expected), RunUntilThrow(9.0f))) return false;
		FinishThrow();
		TestEqual(FString::Printf(TEXT("%d traps"), Expected), Count(), Expected);
	}

	// 상한에서 남은 덫이 모두 비행 중(미착지)이면 교체할 덫이 없어 보류한다.
	TestFalse(TEXT("At the limit with only flying traps no throw starts"), RunUntilThrow(10.0f));
	TArray<APDHunterTrap*> Before = Live();
	// 활성화 대기·속박 중인 덫도 보호한다.
	Before[0]->State = EPDHunterTrapState::Arming;
	Before[1]->State = EPDHunterTrapState::Triggered;
	Before[1]->CapturedPlayer = Player;
	TestFalse(TEXT("Arming and triggered traps are not replaced"), RunUntilThrow(2.0f));
	Before[1]->CapturedPlayer = nullptr;
	Before[1]->State = EPDHunterTrapState::Flying;

	// 미발동 활성 덫이 생기면 그중 가장 먼저 생성된 덫만 교체한다. 수는 상한 그대로다.
	Before[1]->State = EPDHunterTrapState::Armed;
	Before[2]->State = EPDHunterTrapState::Armed;
	TestTrue(TEXT("Armed trap allows a throw at the limit"), RunUntilThrow(0.5f));
	TestEqual(TEXT("Throw start removes nothing"), Count(), 4);
	FinishThrow();
	TArray<APDHunterTrap*> After = Live();
	TestEqual(TEXT("Replacement keeps the limit"), Count(), 4);
	TestFalse(TEXT("Oldest armed trap is replaced"), After.Contains(Before[1]));
	TestTrue(TEXT("Newer armed trap stays"), After.Contains(Before[2]));
	TestTrue(TEXT("Arming trap stays"), After.Contains(Before[0]));
	TestTrue(TEXT("Flying trap stays"), After.Contains(Before[3]));
	TestFalse(TEXT("New trap was spawned"), Before.Contains(After.Last()));

	// 놓는 순간 교체할 덫이 사라졌으면(그사이 발동) 새 덫도 만들지 않고 기존 덫과 쿨타임을 그대로 둔다.
	TestTrue(TEXT("Next replacement throw starts"), RunUntilThrow(9.0f));
	Before = Live();
	const float CooldownBeforeRelease = Traps->NextThrowTime;
	Before[1]->State = EPDHunterTrapState::Triggered;
	Before[1]->CapturedPlayer = Player;
	FinishThrow();
	TestEqual(TEXT("No replaceable trap at release: no spawn"), Count(), 4);
	TestTrue(TEXT("No replaceable trap at release: nothing removed"), Live() == Before);
	TestEqual(TEXT("No replaceable trap at release: cooldown unchanged"), Traps->NextThrowTime, CooldownBeforeRelease);
	Before[1]->CapturedPlayer = nullptr;

	// 놓기 전에 교전 표적을 잃으면 투척을 취소하고 덫·쿨타임을 바꾸지 않는다.
	Before[1]->State = EPDHunterTrapState::Armed;
	TestTrue(TEXT("Throw restarts when an armed trap is back"), RunUntilThrow(0.5f));
	Traps->UpdateThrow(nullptr);
	TestFalse(TEXT("Losing the target cancels the throw"), Traps->IsThrowing());
	TestTrue(TEXT("Cancelled throw changes no trap"), Live() == Before);
	TestEqual(TEXT("Cancelled throw keeps the cooldown"), Traps->NextThrowTime, CooldownBeforeRelease);

	// 레이드 종료: 덫·투척·주기를 모두 정리한다.
	Hunter->EndBossRaid();
	TestEqual(TEXT("Raid end removes traps"), Count(), 0);
	TestFalse(TEXT("Raid end stops throwing"), Traps->IsThrowing());
	TestEqual(TEXT("Raid end resets the throw cycle"), Traps->NextThrowTime, 0.0f);
	for (APDHunterTrap* Trap : Before) if (IsValid(Trap)) Trap->CapturedPlayer = nullptr;
	return true;
}

/**
 * 덫 착지 실패 시 재투척: 실패하면 쿨타임 대신 1.5초 뒤 다시 던지고, 실패 지점 주변 후보는 고르지 않는다.
 * 연속 실패가 상한(2)을 넘으면 보통 쿨타임을 그대로 두고, 성공 착지 하나로 연속 수를 지운다. 레이드 종료 시 기록도 지운다.
 * 한계: 실제 비행·착지는 돌리지 않고(시간만 흐르는 월드) 착지 결과 알림을 직접 부른다. 덫 쪽 알림 연결은 PIE로 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterTrapLandingRetryTest, "PADO.AI.Hunter.TrapLandingRetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDHunterTrapLandingRetryTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Hunter = World->SpawnActorDeferred<APDHunter>(APDHunter::StaticClass(), FTransform());
	Hunter->AutoPossessAI = EAutoPossessAI::Disabled;
	Hunter->FinishSpawning(FTransform());
	World->SpawnActor<AAIController>()->Possess(Hunter);
	Hunter->DispatchBeginPlay();
	Hunter->InitializeForRaid(1);
	Hunter->SetEncounterPhase(EPDBossEncounterPhase::Engaged);
	UPDHunterTrapComponent* Traps = Hunter->GetTrapComponent();
	Traps->TrapQuery = nullptr;
	AActor* Floor = World->SpawnActor<AActor>();
	auto* Box = NewObject<UBoxComponent>(Floor, TEXT("Floor"));
	Box->SetBoxExtent(FVector(3000, 3000, 50));
	Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Floor->SetRootComponent(Box);
	Box->RegisterComponent();
	Floor->SetActorLocation(FVector(0, 0, -150));
	ATPSCharacterBase* Player = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(1500, 0, -10));
	if (!TestTrue(TEXT("Landing retry test actors"), Floor && Player)) return false;

	// 표적이 서 있으므로 표적에 가까운 후보부터 고른다: (600,0) → (0,±600) → (-600,0).
	const TArray<FVector> Candidates = {FVector(600, 0, -100), FVector(0, 600, -100), FVector(-600, 0, -100), FVector(0, -600, -100)};
	auto Now = [World] { return static_cast<float>(World->GetTimeSeconds()); };
	auto Step = [&](const bool bOffer)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_TimeOnly, .1f);
		if (bOffer)
		{
			Traps->QueryTarget = Player;
			Traps->QueryLocations = Candidates;
		}
		Traps->UpdateThrow(Player);
	};
	auto RunUntilThrow = [&](const float Seconds)
	{
		for (int32 I = 0; I < FMath::RoundToInt(Seconds * 10.f); ++I)
		{
			Step(true);
			if (Traps->IsThrowing()) return true;
		}
		return false;
	};
	auto FinishThrow = [&] { for (int32 I = 0; I < 10 && Traps->IsThrowing(); ++I) Step(false); };

	if (!TestTrue(TEXT("First throw"), RunUntilThrow(8.5f))) return false;
	const FVector FirstGoal = Traps->ThrowGoal;
	TestTrue(TEXT("First goal is the candidate nearest the target"), FirstGoal.Equals(Candidates[0]));
	FinishThrow();
	TestTrue(TEXT("Released trap starts the full cooldown"), Traps->NextThrowTime > Now() + 7.0f);

	// 1번째 실패: 쿨타임 대신 1.5초 뒤 다시 던지고, 실패 지점 후보는 고르지 않는다.
	Traps->NotifyTrapLanded(false, FirstGoal);
	TestTrue(TEXT("Failure 1 refunds the cooldown"), Traps->NextThrowTime <= Now() + Traps->LandingFailRetrySeconds + KINDA_SMALL_NUMBER);
	TestFalse(TEXT("No throw right after the failure"), RunUntilThrow(1.3f));
	if (!TestTrue(TEXT("Retry throw after failure 1"), RunUntilThrow(0.5f))) return false;
	TestFalse(TEXT("Retry avoids the failed spot"), Traps->ThrowGoal.Equals(FirstGoal));
	const FVector SecondGoal = Traps->ThrowGoal;
	FinishThrow();

	// 2번째 실패까지는 빠른 재투척.
	Traps->NotifyTrapLanded(false, SecondGoal);
	if (!TestTrue(TEXT("Retry throw after failure 2"), RunUntilThrow(2.0f))) return false;
	TestFalse(TEXT("Second retry avoids both failed spots"), Traps->ThrowGoal.Equals(FirstGoal) || Traps->ThrowGoal.Equals(SecondGoal));
	const FVector ThirdGoal = Traps->ThrowGoal;
	FinishThrow();

	// 3번째 연속 실패는 상한을 넘으므로 보통 쿨타임을 그대로 둔다.
	const float FullCooldown = Traps->NextThrowTime;
	Traps->NotifyTrapLanded(false, ThirdGoal);
	TestEqual(TEXT("Failure over the cap keeps the full cooldown"), Traps->NextThrowTime, FullCooldown);
	TestTrue(TEXT("Full cooldown is still long"), Traps->NextThrowTime > Now() + 7.0f);

	// 성공 착지는 연속 실패 수를 지운다. 이후 실패는 다시 빠른 재투척을 받는다.
	Traps->NotifyTrapLanded(true, FVector(0, -600, -100));
	TestEqual(TEXT("Successful landing clears the failure streak"), Traps->ConsecutiveLandingFailures, 0);
	Traps->NotifyTrapLanded(false, FVector(0, -600, -100));
	TestTrue(TEXT("Failure after a success refunds again"), Traps->NextThrowTime <= Now() + Traps->LandingFailRetrySeconds + KINDA_SMALL_NUMBER);

	// 실패 지점 기록은 FailedSpotSeconds 뒤 풀린다.
	TestTrue(TEXT("Failed spot is avoided now"), Traps->IsNearFailedSpot(FirstGoal));
	Traps->FailedSpots[0].ExpireTime = Now();
	TestFalse(TEXT("Expired failed spot is usable again"), Traps->IsNearFailedSpot(FirstGoal));

	// 레이드 종료: 연속 실패 수와 실패 지점도 지운다.
	Hunter->EndBossRaid();
	TestEqual(TEXT("Raid end clears the failure streak"), Traps->ConsecutiveLandingFailures, 0);
	TestEqual(TEXT("Raid end clears failed spots"), Traps->FailedSpots.Num(), 0);
	return true;
}
#endif
