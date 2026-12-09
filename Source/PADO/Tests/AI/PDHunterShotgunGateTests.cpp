#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AIController.h"
#include "AI/Boss/Hunter/PDHunter.h"
#include "AI/Boss/Hunter/PDHunterCombatComponent.h"
#include "AI/Boss/Hunter/PDHunterTrapComponent.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "Item/Fragment/PDConsumeMagazineAmmoFragment.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "AbilitySystem/Targeting/PDSelfTargeting.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/PDWorldItemActor.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Tag/PDItemGameplayTags.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDItemTestUtils.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterShotgunGateTest, "PADO.AI.Hunter.ShotgunGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 샷건 몸 정렬·투척 복귀 차단. PADO.AI.Hunter.WeaponSwitch와 같은 시험 무기로 실제 공용 발사 반복(FireLoop 타이머)을 돌린다.
 * 대역: 몸 회전은 SetActorRotation으로 직접 정한다(시험 월드는 이동 컴포넌트 회전을 돌리지 않는다).
 *       투척은 투척 시작 시각만 넣고 공격을 멈춘 뒤, 실제 투척 종료(EndThrow)를 부른다(EQS·덫 생성은 PADO.AI.Hunter.TrapThrow).
 * 범위 밖: 실제 회전 속도로 정렬되기까지의 시간, ABP 투척 클립·가중치 복귀와 WeaponReturnSeconds의 일치, 컨트롤러 판단 주기.
 */
bool FPDHunterShotgunGateTest::RunTest(const FString& Parameters)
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
	// 이 시험은 몸 정렬·투척 차단만 본다. 샷건 교전 한도(발 수·시간)는 PADO.AI.Hunter.ShotgunBurst에서 본다.
	Combat->ShotgunBurstShots = 1000;
	Combat->ShotgunBurstSeconds = 1000.f;
	auto* Traps = Hunter->GetTrapComponent();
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
	// 실제 사냥꾼 샷건처럼 누르고 있는 동안 0.8초마다 쏜다. 재장전 없이 끝까지 보도록 넉넉히 넣는다.
	auto* Shotgun = MakeWeapon(TAG_PD_Item_Id_Weapon_AssaultRifle, 20, EPDFireMode::Automatic, .8f);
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
	AddEquipment(0, *Shotgun, 20);
	AddEquipment(1, *Sniper, 2);
	if (!TestTrue(*Error, Inventory->ServerApplySnapshot(Snapshot, Error))) return false;
	auto SpawnTarget = [World](const FVector& Location)
	{
		auto* Actor = World->SpawnActor<AActor>();
		auto* Root = NewObject<USceneComponent>(Actor);
		Actor->SetRootComponent(Root); Root->RegisterComponent();
		Actor->SetActorLocation(Location);
		return Actor;
	};
	AActor* Target = SpawnTarget(FVector(600, 0, 0));
	AActor* SideTarget = SpawnTarget(FVector(0, 600, 0));

	TArray<float> Shots;
	const FDelegateHandle ShotHandle = Hunter->GetHeldItemComponent()->OnLocalShotFired.AddLambda(
		[&](APDWorldItemActor* Item) { if (Item->GetItemDefinition() == Shotgun) Shots.Add(static_cast<float>(World->GetTimeSeconds())); });
	ON_SCOPE_EXIT { Hunter->GetHeldItemComponent()->OnLocalShotFired.Remove(ShotHandle); };
	auto Ammo = [&] { FPDItemInstance Item; Inventory->GetEquippedItem(0, Item); return Item.LoadedAmmo; };
	auto Face = [Hunter](const float Yaw) { Hunter->SetActorRotation(FRotator(0, Yaw, 0)); };
	// 시간과 공용 발사 반복 타이머만 진행한다(사냥꾼 판단 없음). 판단 사이의 후속 발을 확인한다.
	auto RunTimers = [&](const float Seconds)
	{
		for (int32 I = 0; I < FMath::RoundToInt(Seconds * 10.f); ++I)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_TimeOnly, .1f);
			World->GetTimerManager().Tick(.1f);
		}
	};
	auto Advance = [&](const float Seconds, AActor* Current)
	{
		for (int32 I = 0; I < FMath::RoundToInt(Seconds * 10.f); ++I)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_TimeOnly, .1f);
			World->GetTimerManager().Tick(.1f);
			Combat->UpdateAttack(Current, true, .1f, 3000.f);
		}
	};
	auto IntervalsKept = [&]
	{
		for (int32 I = 1; I < Shots.Num(); ++I) if (Shots[I] - Shots[I - 1] < .8f - .01f) return false;
		return true;
	};
	Inventory->ServerSelectEquipmentSlot(0);

	// 1) 몸이 크게 돌아서 있으면 샷건을 들어도 쏘지 않는다. 몸을 순간 회전시키지 않는다.
	Face(90.f);
	Combat->UpdateAttack(Target, true, 0.f, 3000.f);
	Advance(1.f, Target);
	TestEqual(TEXT("Shotgun phase while turning"), Combat->GetPhase(), EPDHunterAttackPhase::Shotgun);
	TestEqual(TEXT("No shot while the body faces away"), Shots.Num(), 0);
	TestFalse(TEXT("Trigger is not held while misaligned"), Combat->bTriggerHeld);
	TestEqual(TEXT("Per-shot gate is closed while misaligned"), Hunter->GetAimState(), EPDAimState::Idle);
	TestTrue(TEXT("The body is not snapped toward the aim"), FMath::IsNearlyEqual(Hunter->GetActorRotation().Yaw, 90.0, 0.1));

	// 2) 시작 각(15도) 안으로 돌아서면 쏜다. 높이만 다른 조준점은 막지 않는다.
	Face(10.f);
	Advance(.1f, Target);
	TestEqual(TEXT("Aligned body fires"), Shots.Num(), 1);
	TestTrue(TEXT("Trigger is held after alignment"), Combat->bTriggerHeld);
	TestEqual(TEXT("Per-shot gate is open while aligned"), Hunter->GetAimState(), EPDAimState::Shouldered);
	const FVector SavedAim = Combat->AimPoint;
	Combat->AimPoint = FVector(300, 0, 800);
	TestTrue(TEXT("A high aim point in front is aligned"), Combat->IsBodyFacingAim(Combat->ShotgunFireStartAngleDegrees));
	Combat->AimPoint = FVector(10, 0, -500);
	TestTrue(TEXT("An aim point almost straight below is not rejected"), Combat->IsBodyFacingAim(Combat->ShotgunFireStartAngleDegrees));
	Combat->AimPoint = SavedAim;

	// 3) 누르고 있는 동안은 중단 각(30도)까지 유지한다(경계에서 누름·놓음 반복 없음).
	Face(25.f);
	// 시험 월드는 틱 밖에서 건 타이머를 다음 틱에 활성화하므로 다음 발(0.8초)이 최대 두 틱 늦을 수 있다.
	Advance(1.f, Target);
	TestTrue(TEXT("Between start and stop angles the trigger stays held"), Combat->bTriggerHeld);
	TestEqual(TEXT("Held trigger keeps firing at the interval"), Shots.Num(), 2);

	// 4) 연사 중 중단 각을 넘으면 판단 전에도 공용 발사 반복의 다음 발이 막힌다. 탄약은 쓰지 않는다.
	const int32 AmmoBeforeTurn = Ammo();
	Face(45.f);
	RunTimers(1.f);
	TestEqual(TEXT("Follow-up shots are blocked between decisions"), Shots.Num(), 2);
	TestEqual(TEXT("Blocked shots use no ammo"), Ammo(), AmmoBeforeTurn);
	Advance(.1f, Target);
	TestFalse(TEXT("The next decision releases the trigger"), Combat->bTriggerHeld);
	// 다시 25도(시작 각 밖)로 돌아와도 바로 누르지 않는다.
	Face(25.f);
	Advance(1.f, Target);
	TestEqual(TEXT("Re-press needs the start angle"), Shots.Num(), 2);
	TestFalse(TEXT("Trigger stays released outside the start angle"), Combat->bTriggerHeld);
	Face(0.f);
	Advance(.1f, Target);
	TestEqual(TEXT("Realigned body fires again"), Shots.Num(), 3);
	TestTrue(TEXT("Release and re-press keep the shot interval"), IntervalsKept());
	TestEqual(TEXT("Ammo matches real shots"), Ammo(), 20 - Shots.Num());

	// 5) 표적이 바뀌면 이전 표적의 조준점으로 정렬을 판단하지 않는다.
	Advance(.1f, SideTarget);
	TestTrue(TEXT("The new target's aim point is used"), FMath::Abs(Combat->AimPoint.Y - 600.f) < 200.f);
	const int32 ShotsBeforeSwitch = Shots.Num();
	Advance(1.f, SideTarget);
	TestEqual(TEXT("No shot at a new target until the body turns"), Shots.Num(), ShotsBeforeSwitch);
	Face(90.f);
	Advance(.9f, SideTarget);
	TestEqual(TEXT("Turning to the new target fires"), Shots.Num(), ShotsBeforeSwitch + 1);
	TestTrue(TEXT("Target switch keeps the shot interval"), IntervalsKept());

	// 6) 투척 중과 무기 복귀 중에는 쏘지 않는다. 투척이 끝난 같은 판단에서도 복귀 대기가 막는다.
	Face(0.f);
	Advance(.1f, Target);
	Combat->StopAttack(); // 투척 시작(UpdateThrow)과 같은 정리.
	Traps->ThrowStartServerTime = World->GetTimeSeconds();
	const int32 ShotsBeforeThrow = Shots.Num();
	Advance(.8f, Target);
	TestEqual(TEXT("No shot during the throw"), Shots.Num(), ShotsBeforeThrow);
	Traps->EndThrow();
	Combat->UpdateAttack(Target, true, 0.f, 3000.f);
	TestTrue(TEXT("Weapon return wait starts when the throw ends"), Traps->IsWeaponReturning());
	TestEqual(TEXT("No shot on the same decision the throw ends"), Shots.Num(), ShotsBeforeThrow);
	const float ReturnEnd = Traps->WeaponReturnEndTime;
	Advance(.1f, Target);
	TestEqual(TEXT("Repeated decisions do not extend the wait"), Traps->WeaponReturnEndTime, ReturnEnd);
	Traps->EndThrow();
	TestEqual(TEXT("Ending again without a throw changes nothing"), Traps->WeaponReturnEndTime, ReturnEnd);
	// 복귀가 끝나도 몸이 돌아서 있지 않으면 계속 쏘지 않는다.
	Face(90.f);
	Advance(Traps->WeaponReturnSeconds + .2f, Target);
	TestFalse(TEXT("The return wait expires on time"), Traps->IsWeaponReturning());
	TestEqual(TEXT("No shot after the wait while misaligned"), Shots.Num(), ShotsBeforeThrow);
	Face(0.f);
	Advance(.1f, Target);
	TestEqual(TEXT("Fires after the wait once aligned"), Shots.Num(), ShotsBeforeThrow + 1);
	TestTrue(TEXT("The throw does not shorten the shot interval"), IntervalsKept());

	// 이미 누른 방아쇠도 투척 상태가 되면 공용 발사 반복이 막는다(판단 사이 대역: 시작 시각만 넣는다).
	Advance(.9f, Target);
	const int32 ShotsBeforeLateThrow = Shots.Num();
	TestTrue(TEXT("Trigger held before the late throw"), Combat->bTriggerHeld);
	Traps->ThrowStartServerTime = World->GetTimeSeconds();
	RunTimers(1.f);
	TestEqual(TEXT("Held trigger cannot fire during a throw"), Shots.Num(), ShotsBeforeLateThrow);
	Traps->ThrowStartServerTime = 0.f;
	TestEqual(TEXT("Ammo still matches real shots"), Ammo(), 20 - Shots.Num());

	// 7) 정리: 전부 정리하면 복귀 대기를 남기지 않고, 교전이 아니면 방아쇠를 놓는다.
	Traps->ThrowStartServerTime = World->GetTimeSeconds();
	Traps->EndThrow();
	Traps->ClearTraps();
	TestFalse(TEXT("Clearing traps clears the return wait"), Traps->IsThrowingOrReturning());
	Combat->UpdateAttack(nullptr, false, 0.f, 3000.f);
	TestFalse(TEXT("No target releases the trigger"), Combat->bTriggerHeld);
	TestEqual(TEXT("No target returns to idle"), Combat->GetPhase(), EPDHunterAttackPhase::Idle);
	return true;
}

#endif
