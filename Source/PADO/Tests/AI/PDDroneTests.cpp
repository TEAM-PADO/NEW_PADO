#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AI/Components/PDAITargetSensingComponent.h"
#include "AI/Components/PDAIWeaponControlComponent.h"
#include "AI/Drone/PDDrone.h"
#include "AI/Drone/PDDroneAttackAbility.h"
#include "AI/Drone/PDDroneAnimInstance.h"
#include "AI/Drone/PDDroneController.h"
#include "AI/Drone/PDDroneMovementComponent.h"
#include "AI/GunAI/PDSearchLightComponent.h"
#include "AI/RangedEnemy/Equipment/PDAIEquipmentComponent.h"
#include "AI/RangedEnemy/Equipment/PDAIEquipmentPreset.h"
#include "StateTree.h"
#include "Components/StateTreeComponent.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "AbilitySystem/Targeting/PDSelfTargeting.h"
#include "AbilitySystem/Targeting/PDTargetingCollision.h"
#include "Character/PDHealthComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Core/PDCollisionChannels.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Component/PDWeaponMagazineComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Fragment/PDConsumeMagazineAmmoFragment.h"
#include "Item/PDWorldItemActor.h"
#include "Item/Tag/PDItemGameplayTags.h"
#include "TPSCharacterBase.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDItemTestUtils.h"
#include "Tests/PDTestWorldUtils.h"

namespace PDDroneTests
{
	/** 빙의(StateTree 시작 없음)와 BeginPlay를 거친 드론. 컨트롤러 판단은 시험이 직접 부른다. */
	APDDrone* SpawnDrone(UWorld& World, const FVector& Location, APDDroneController*& OutController,
		const bool bHolderSocket = false)
	{
		APDDrone* Drone = World.SpawnActorDeferred<APDDrone>(APDDrone::StaticClass(), FTransform(Location), nullptr,
			nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Drone) return nullptr;
		Drone->AutoPossessAI = EAutoPossessAI::Disabled;
		Drone->FinishSpawning(FTransform(Location));
		OutController = World.SpawnActor<APDDroneController>();
		if (!OutController) return nullptr;
		OutController->SetSkipStateTreeStartForTests(true);
		OutController->Possess(Drone);
		if (bHolderSocket && !PDCharacterTestUtils::ConfigureHolderSocket(Drone)) return nullptr;
		Drone->DispatchBeginPlay();
		return Drone;
	}

	AActor* SpawnBox(UWorld& World, const FVector& Center, const FVector& Extent)
	{
		AActor* Actor = World.SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
		Actor->SetRootComponent(Box);
		Box->SetBoxExtent(Extent);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Box->RegisterComponent();
		Actor->SetActorLocation(Center);
		return Actor;
	}

	bool IsAttackActive(const APDDrone& Drone)
	{
		const UPDAbilitySystemComponent* ASC = Drone.GetPDAbilitySystemComponent();
		const FGameplayAbilitySpec* Spec = ASC ? ASC->FindAbilitySpecFromClass(Drone.GetAttackAbilityClass()) : nullptr;
		return Spec && Spec->IsActive();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDroneFlightMathTest, "PADO.AI.Drone.Flight.Math",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 높이 유지 입력, 천장 아래 목표 높이, 총 팔 조준 각도 계산. 월드 없이 값만 본다. */
bool FPDDroneFlightMathTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Far below the target height climbs at the input limit"),
		UPDDroneMovementComponent::ComputeAltitudeInput(0.0f, 250.0f, 100.0f, 0.8f), 0.8f);
	TestEqual(TEXT("Half the response distance above descends at half the limit"),
		UPDDroneMovementComponent::ComputeAltitudeInput(300.0f, 250.0f, 100.0f, 0.8f), -0.4f);
	TestEqual(TEXT("At the target height gives no vertical input"),
		UPDDroneMovementComponent::ComputeAltitudeInput(250.0f, 250.0f, 100.0f, 0.8f), 0.0f);

	TestEqual(TEXT("No ceiling keeps the hover height"),
		UPDDroneMovementComponent::ClampFeetZUnderCeiling(0.0f, 250.0f, TOptional<float>(), 60.0f, 40.0f, 30.0f), 250.0f);
	TestEqual(TEXT("A high ceiling keeps the hover height"),
		UPDDroneMovementComponent::ClampFeetZUnderCeiling(0.0f, 250.0f, 1000.0f, 60.0f, 40.0f, 30.0f), 250.0f);
	TestEqual(TEXT("A low ceiling lowers the feet below it with clearance"),
		UPDDroneMovementComponent::ClampFeetZUnderCeiling(0.0f, 250.0f, 300.0f, 60.0f, 40.0f, 30.0f), 200.0f);
	TestEqual(TEXT("A very low ceiling keeps the minimum ground clearance"),
		UPDDroneMovementComponent::ClampFeetZUnderCeiling(0.0f, 250.0f, 100.0f, 60.0f, 40.0f, 30.0f), 30.0f);

	TestTrue(TEXT("Aim inside the range is kept"), UPDDroneAnimInstance::ComputeLocalAim(
		FRotator(-20.0f, 30.0f, 0.0f), FRotator::ZeroRotator, 30.0f, 60.0f, 45.0f).Equals(FRotator(-20.0f, 30.0f, 0.0f), 0.01f));
	TestTrue(TEXT("Aim outside the range is clamped"), UPDDroneAnimInstance::ComputeLocalAim(
		FRotator(-80.0f, 100.0f, 0.0f), FRotator::ZeroRotator, 30.0f, 60.0f, 45.0f).Equals(FRotator(-60.0f, 45.0f, 0.0f), 0.01f));
	TestTrue(TEXT("Aim is measured from the body across the yaw wrap"), UPDDroneAnimInstance::ComputeLocalAim(
		FRotator(0.0f, 10.0f, 0.0f), FRotator(0.0f, 350.0f, 0.0f), 30.0f, 60.0f, 45.0f).Equals(FRotator(0.0f, 20.0f, 0.0f), 0.01f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDroneNavFeetTest, "PADO.AI.Drone.Flight.NavFeet",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 내비 기준 발 위치가 드론 아래 지면이고, 목표 높이가 천장 아래로 낮아진다.
 * 범위 밖: 실제 NavMesh 경로 따라가기와 CharacterMovement 비행 시뮬레이션(PIE에서 확인).
 */
bool FPDDroneNavFeetTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDDroneController* Controller = nullptr;
	APDDrone* Drone = PDDroneTests::SpawnDrone(*World, FVector(0.0f, 0.0f, 500.0f), Controller);
	if (!TestNotNull(TEXT("Drone"), Drone)) return false;
	UPDDroneMovementComponent* Movement = Drone->GetDroneMovement();
	if (!TestNotNull(TEXT("Drone uses the flying drone movement"), Movement)) return false;
	TestEqual(TEXT("Drone starts flying"), Movement->MovementMode.GetValue(), MOVE_Flying);
	TestTrue(TEXT("Drone can fly as a nav agent"), Movement->NavAgentProps.bCanFly);

	const float HalfHeight = Drone->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	++GFrameCounter;
	TestTrue(TEXT("Without ground the feet are the hover height below the capsule"),
		FMath::IsNearlyEqual(Drone->GetNavAgentLocation().Z, 500.0f - HalfHeight - Movement->HoverHeight, 1.0f));

	PDDroneTests::SpawnBox(*World, FVector(0.0f, 0.0f, -10.0f), FVector(1000.0f, 1000.0f, 10.0f));
	++GFrameCounter;
	TestTrue(TEXT("Feet are on the ground below the drone"), FMath::IsNearlyEqual(Drone->GetNavAgentLocation().Z, 0.0f, 1.0f));
	TestTrue(TEXT("Feet keep the drone's horizontal position"),
		FVector::Dist2D(Drone->GetNavAgentLocation(), Drone->GetActorLocation()) < 1.0f);
	TestTrue(TEXT("Open sky keeps the hover height"),
		FMath::IsNearlyEqual(Movement->ComputeTargetFeetZ(FVector(0.0f, 0.0f, 100.0f), 0.0f), Movement->HoverHeight, 1.0f));

	// 천장 아랫면 300cm. 캡슐 높이와 간격만큼 내려온 높이를 목표로 한다.
	PDDroneTests::SpawnBox(*World, FVector(0.0f, 0.0f, 310.0f), FVector(1000.0f, 1000.0f, 10.0f));
	TestTrue(TEXT("A ceiling lowers the target height"), FMath::IsNearlyEqual(
		Movement->ComputeTargetFeetZ(FVector(0.0f, 0.0f, 100.0f), 0.0f), 300.0f - HalfHeight * 2.0f - Movement->CeilingClearance, 1.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDroneSteeringTest, "PADO.AI.Drone.Combat.Steering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 교전 비행 방향: 거리 유지, 선회 방향, 드론 간 간격. 수평이고 크기 1 이하다. */
bool FPDDroneSteeringTest::RunTest(const FString& Parameters)
{
	FPDDroneSteeringInput Input;
	Input.TargetLocation = FVector::ZeroVector;
	Input.MinDistance = 700.0f;
	Input.MaxDistance = 1400.0f;
	Input.RadialWeight = 1.0f;
	Input.OrbitWeight = 0.0f;

	Input.DroneLocation = FVector(300.0f, 0.0f, 200.0f);
	FVector Move = APDDroneController::ComputeCombatSteering(Input);
	TestTrue(TEXT("Too close moves away from the target"), Move.Equals(FVector(1.0f, 0.0f, 0.0f), 0.01f));
	Input.DroneLocation = FVector(2500.0f, 0.0f, 200.0f);
	Move = APDDroneController::ComputeCombatSteering(Input);
	TestTrue(TEXT("Too far moves toward the target"), Move.X < -0.9f && FMath::IsNearlyZero(Move.Z));

	Input.DroneLocation = FVector(1000.0f, 0.0f, 200.0f);
	Input.OrbitWeight = 0.7f;
	Input.OrbitSign = 1.0f;
	Move = APDDroneController::ComputeCombatSteering(Input);
	TestTrue(TEXT("Inside the band only orbits counterclockwise"), Move.Equals(FVector(0.0f, 0.7f, 0.0f), 0.01f));
	Input.OrbitSign = -1.0f;
	Move = APDDroneController::ComputeCombatSteering(Input);
	TestTrue(TEXT("The orbit sign flips the direction"), Move.Equals(FVector(0.0f, -0.7f, 0.0f), 0.01f));

	Input.Separation = FVector(0.0f, 1.0f, 0.0f);
	Input.SeparationWeight = 0.7f;
	Move = APDDroneController::ComputeCombatSteering(Input);
	TestTrue(TEXT("Separation adds to the orbit"), Move.IsNearlyZero(0.01f));

	Input.Separation = FVector(1.0f, 1.0f, 0.0f);
	Input.SeparationWeight = 2.0f;
	Input.Avoidance = FVector(0.0f, 0.0f, 1.0f);
	Input.AvoidanceWeight = 5.0f;
	Move = APDDroneController::ComputeCombatSteering(Input);
	TestTrue(TEXT("Steering stays horizontal and at most full input"), FMath::IsNearlyZero(Move.Z) && Move.Size() <= 1.0f + KINDA_SMALL_NUMBER);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDroneBehaviorTest, "PADO.AI.Drone.Behavior",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 순찰 → 발견(연속 목격) → 교전(무기 전개·사격 능력) → 시야 상실 유예 → 수색 → 순찰, 소음 수색, 사망 정지.
 * 대역: 보이는 대상 목록을 직접 넣는다(지각·시야 검사는 공용 감지 시험이 본다). NavMesh가 없어 이동은 즉시 끝난다.
 * 범위 밖: StateTree 에셋의 전환 배선(ST_Drone), 실제 비행 경로.
 */
bool FPDDroneBehaviorTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDDroneController* Controller = nullptr;
	APDDrone* Drone = PDDroneTests::SpawnDrone(*World, FVector(0.0f, 0.0f, 300.0f), Controller);
	ATPSCharacterBase* Player = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(800.0f, 0.0f, 90.0f));
	if (!TestNotNull(TEXT("Drone"), Drone) || !TestNotNull(TEXT("Player"), Player)) return false;
	const TArray<AActor*> Seen = {Player};
	const TArray<AActor*> Nobody;
	auto Step = [Controller](const TArray<AActor*>& Visible, const int32 Steps)
	{
		for (int32 Index = 0; Index < Steps; ++Index) Controller->UpdateDecision(Visible, 0.1f);
	};

	TestEqual(TEXT("Drone starts on patrol"), Controller->GetBehavior(), EPDDroneBehavior::Patrol);
	TestFalse(TEXT("Weapon starts folded"), Drone->IsWeaponDeployed());
	Step(Seen, 2);
	TestFalse(TEXT("A short glimpse does not start combat"), Controller->HasTransitionSignal(EPDDroneTransitionSignal::CombatRequested));
	Step(Seen, 3);
	TestTrue(TEXT("Continuous sight requests combat"), Controller->HasTransitionSignal(EPDDroneTransitionSignal::CombatRequested));

	TestTrue(TEXT("Combat starts"), Controller->EnterStateTreeBehavior(EPDDroneBehavior::Combat));
	TestEqual(TEXT("Combat behavior"), Controller->GetBehavior(), EPDDroneBehavior::Combat);
	TestEqual(TEXT("The seen player is the target"), Controller->GetCurrentTarget(), static_cast<AActor*>(Player));
	TestTrue(TEXT("Weapon deploys in combat"), Drone->IsWeaponDeployed());
	Step(Seen, 1);
	TestTrue(TEXT("Target is visible"), Controller->IsTargetVisible());
	TestTrue(TEXT("Close visible target is flown around directly"), Controller->bSteering);
	TestTrue(TEXT("Attack ability runs while the target is visible"), PDDroneTests::IsAttackActive(*Drone));

	Step(Nobody, 5);
	TestFalse(TEXT("A short loss of sight keeps combat"), Controller->HasTransitionSignal(EPDDroneTransitionSignal::TargetLost));
	Step(Nobody, 6);
	TestTrue(TEXT("Loss of sight past the grace requests a search"), Controller->HasTransitionSignal(EPDDroneTransitionSignal::TargetLost));
	TestFalse(TEXT("Attack stops when the target is lost"), PDDroneTests::IsAttackActive(*Drone));

	TestTrue(TEXT("Search starts"), Controller->EnterStateTreeBehavior(EPDDroneBehavior::Search));
	TestEqual(TEXT("Search behavior"), Controller->GetBehavior(), EPDDroneBehavior::Search);
	TestTrue(TEXT("Search goes to the last seen location"), Controller->SearchClue.Equals(Player->GetActorLocation(), 1.0f));
	Step(Nobody, FMath::CeilToInt(Controller->SearchSeconds / 0.1f) + 2);
	TestTrue(TEXT("Search time ends the search"), Controller->HasTransitionSignal(EPDDroneTransitionSignal::SearchFinished));

	TestTrue(TEXT("Patrol resumes"), Controller->EnterStateTreeBehavior(EPDDroneBehavior::Patrol));
	TestNull(TEXT("Patrol clears the target"), Controller->GetCurrentTarget());
	TestFalse(TEXT("Weapon folds on patrol"), Drone->IsWeaponDeployed());

	const FVector Noise(500.0f, 500.0f, 0.0f);
	Controller->TargetSensing->RememberNoise(Noise);
	Step(Nobody, 1);
	TestTrue(TEXT("Hostile noise on patrol requests an investigation"), Controller->HasTransitionSignal(EPDDroneTransitionSignal::InvestigateRequested));
	TestTrue(TEXT("Investigation starts"), Controller->EnterStateTreeBehavior(EPDDroneBehavior::Search));
	TestTrue(TEXT("Investigation goes to the noise"), Controller->SearchClue.Equals(Noise, 1.0f));
	Step(Seen, 1);
	TestTrue(TEXT("Seeing a player while searching requests combat at once"), Controller->HasTransitionSignal(EPDDroneTransitionSignal::CombatRequested));
	TestTrue(TEXT("Combat starts again"), Controller->EnterStateTreeBehavior(EPDDroneBehavior::Combat));
	Step(Seen, 1);

	TestTrue(TEXT("Death succeeds"), Drone->GetHealthComponent()->Kill(nullptr, nullptr));
	TestEqual(TEXT("Death stops the drone"), Controller->GetBehavior(), EPDDroneBehavior::Stopped);
	TestFalse(TEXT("Death stops the attack"), PDDroneTests::IsAttackActive(*Drone));
	TestFalse(TEXT("A stopped drone raises no transition"), Controller->HasTransitionSignal(EPDDroneTransitionSignal::CombatRequested));
	Step(Seen, 3);
	TestEqual(TEXT("A stopped drone does not act"), Controller->GetBehavior(), EPDDroneBehavior::Stopped);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDroneStateTreeTest, "PADO.AI.Drone.StateTree",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 실제 ST_Drone으로 순찰 → (소음) 수색 → (교전 요청) 교전 → (시야 상실) 수색 → (수색 완료) 순찰, 사망 시 정지.
 * 전환 조건마다 다른 신호가 저장됐는지 본다. 대역: StateTree 컴포넌트를 직접 틱하고, 교전 요청은 컨트롤러에 직접 넣는다
 * (시험 월드의 지각은 아무것도 보지 못한다). 범위 밖: 실제 비행·사격(PADO.AI.Drone.Attack, PIE).
 */
bool FPDDroneStateTreeTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDDrone* Drone = World->SpawnActorDeferred<APDDrone>(APDDrone::StaticClass(), FTransform(FVector(0.0f, 0.0f, 300.0f)),
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("Drone"), Drone)) return false;
	Drone->AutoPossessAI = EAutoPossessAI::Disabled;
	Drone->FinishSpawning(FTransform(FVector(0.0f, 0.0f, 300.0f)));
	APDDroneController* Controller = World->SpawnActor<APDDroneController>();
	Controller->Possess(Drone);
	Drone->DispatchBeginPlay();
	if (!TestTrue(TEXT("ST_Drone starts on possession"), Controller->StateTreeAI->IsRunning())) return false;
	auto Tick = [Controller](const int32 Steps)
	{
		for (int32 Index = 0; Index < Steps; ++Index)
		{
			++GFrameCounter;
			Controller->StateTreeAI->TickComponent(0.1f, LEVELTICK_All, nullptr);
		}
	};

	Tick(3);
	TestEqual(TEXT("Starts on patrol"), Controller->GetBehavior(), EPDDroneBehavior::Patrol);
	Controller->TargetSensing->RememberNoise(FVector(300.0f, 0.0f, 0.0f));
	Tick(3);
	TestEqual(TEXT("Noise moves patrol to search"), Controller->GetBehavior(), EPDDroneBehavior::Search);

	ATPSCharacterBase* Player = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(800.0f, 0.0f, 90.0f));
	if (!TestNotNull(TEXT("Player"), Player)) return false;
	Controller->RequestCombat(Player);
	Tick(3);
	TestEqual(TEXT("Combat request moves search to combat"), Controller->GetBehavior(), EPDDroneBehavior::Combat);
	TestEqual(TEXT("Combat targets the requested player"), Controller->GetCurrentTarget(), static_cast<AActor*>(Player));
	Tick(FMath::CeilToInt(Controller->LostSightGraceSeconds / 0.1f) + 4);
	TestEqual(TEXT("Unseen target moves combat to search"), Controller->GetBehavior(), EPDDroneBehavior::Search);
	Tick(FMath::CeilToInt(Controller->SearchSeconds / 0.1f) + 6);
	TestEqual(TEXT("Finished search returns to patrol"), Controller->GetBehavior(), EPDDroneBehavior::Patrol);

	Drone->GetHealthComponent()->Kill(nullptr, nullptr);
	TestEqual(TEXT("Death stops the drone"), Controller->GetBehavior(), EPDDroneBehavior::Stopped);
	TestFalse(TEXT("Death stops the StateTree"), Controller->StateTreeAI->IsRunning());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDroneAttackTest, "PADO.AI.Drone.Attack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 사격 능력: 준비 시간 뒤 연발, 연발 사이 휴식, 탄창이 비면 공용 재장전 후 쉬었다가 다시 사격, 표적을 잃으면 끝.
 * 시험 무기: 몽타주 없는 10발 탄창, 자동 0.1초 간격, 자기 대상 판정(사격 판정은 공용 Fire Action 시험이 본다).
 * 대역: 표적과 시야는 컨트롤러 값으로 직접 정한다. 시간과 타이머만 진행한다.
 */
bool FPDDroneAttackTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDDroneController* Controller = nullptr;
	APDDrone* Drone = PDDroneTests::SpawnDrone(*World, FVector::ZeroVector, Controller, true);
	if (!TestNotNull(TEXT("Drone with a test hand socket"), Drone)) return false;

	UPDItemDefinition* Gun = PDItemTestUtils::MakeHeldItemDefinition(World, 10);
	Gun->ItemId = TAG_PD_Item_Id_Weapon_AssaultRifle;
	UPDFireActionDefinition* Fire = NewObject<UPDFireActionDefinition>(Gun);
	Fire->FireMode = EPDFireMode::Automatic;
	Fire->ShotInterval = 0.1f;
	Fire->ActionTargeting = NewObject<UPDSelfTargeting>(Fire);
	auto& Hook = Fire->ActionHooks.AddDefaulted_GetRef();
	Hook.HookTag = TAG_PD_ActionHook_OnExecuteStart;
	Hook.Fragments.Add(NewObject<UPDConsumeMagazineAmmoFragment>(Fire));
	Gun->UseAction = Fire;
	UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
	FString Error;
	if (!TestTrue(*Error, Catalog->Initialize({Gun}, Error))) return false;
	UPDInventoryComponent* Inventory = Drone->GetInventoryComponent();
	Inventory->SetCatalogOverride(Catalog);
	auto Snapshot = Inventory->MakeSnapshot();
	auto& Entry = Snapshot.Equipment.AddDefaulted_GetRef();
	Entry.SlotIndex = 0;
	Entry.Item = FPDItemInstance::MakeNew(Gun->ItemId, 1);
	Entry.Item.LoadedAmmo = 10;
	if (!TestTrue(*Error, Inventory->ServerApplySnapshot(Snapshot, Error))) return false;
	Inventory->ServerSelectEquipmentSlot(0);
	if (!TestNotNull(TEXT("Drone holds the gun"), Drone->GetWeaponControlComponent()->GetHeldWeapon())) return false;

	AActor* Target = World->SpawnActor<AActor>();
	USceneComponent* Root = NewObject<USceneComponent>(Target);
	Target->SetRootComponent(Root);
	Root->RegisterComponent();
	Target->SetActorLocation(FVector(600.0f, 0.0f, 0.0f));
	Controller->Behavior = EPDDroneBehavior::Combat;
	Controller->CurrentTarget = Target;
	Controller->bTargetVisible = true;

	TArray<float> Shots;
	UPDHeldItemComponent* HeldItems = Drone->GetHeldItemComponent();
	const FDelegateHandle ShotHandle = HeldItems->OnLocalShotFired.AddLambda(
		[&](APDWorldItemActor*) { Shots.Add(static_cast<float>(World->GetTimeSeconds())); });
	ON_SCOPE_EXIT { HeldItems->OnLocalShotFired.Remove(ShotHandle); };
	auto Run = [&](const float Seconds)
	{
		for (int32 Index = 0; Index < FMath::RoundToInt(Seconds / 0.05f); ++Index)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_TimeOnly, 0.05f);
			World->GetTimerManager().Tick(0.05f);
		}
	};

	const float Start = static_cast<float>(World->GetTimeSeconds());
	TestTrue(TEXT("Attack ability activates"), Drone->GetWeaponControlComponent()->ActivateAttackAbility(Drone->GetAttackAbilityClass()));
	Run(0.9f);
	TestEqual(TEXT("No shot during preparation"), Shots.Num(), 0);
	Run(9.1f);

	// 0.5초 넘게 비면 다른 연발로 본다.
	TArray<int32> Volleys;
	TArray<float> Gaps;
	for (int32 Index = 0; Index < Shots.Num(); ++Index)
	{
		if (Index == 0 || Shots[Index] - Shots[Index - 1] > 0.5f)
		{
			if (Index > 0) Gaps.Add(Shots[Index] - Shots[Index - 1]);
			Volleys.Add(0);
		}
		++Volleys.Last();
	}
	if (!TestTrue(TEXT("Several volleys were fired"), Volleys.Num() >= 2)) return false;
	TestTrue(TEXT("First shot comes after preparation"), Shots[0] - Start >= 1.0f - 0.06f);
	TestTrue(TEXT("First volley fires the configured shot count"), Volleys[0] >= 4 && Volleys[0] <= 8);
	for (const float Gap : Gaps)
	{
		TestTrue(*FString::Printf(TEXT("Volleys are separated by a rest (%.2f s)"), Gap), Gap >= 0.8f - 0.06f);
	}
	TestTrue(TEXT("Empty magazine is reloaded and firing continues"), Shots.Num() > 10);
	bool bReloadPauseSeen = false;
	for (const float Gap : Gaps) bReloadPauseSeen |= Gap >= 2.0f - 0.06f;
	TestTrue(TEXT("Reload adds a pause before the next volley"), bReloadPauseSeen);

	Controller->CurrentTarget.Reset();
	Controller->bTargetVisible = false;
	const int32 ShotsBeforeLoss = Shots.Num();
	Run(3.0f);
	TestFalse(TEXT("Losing the target ends the attack"), PDDroneTests::IsAttackActive(*Drone));
	TestTrue(TEXT("No more than the volley in progress after losing the target"), Shots.Num() - ShotsBeforeLoss <= 8);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDroneBlueprintTest, "PADO.AI.Drone.Blueprint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 저장된 BP_PDDrone이 팩 메시·시야 소켓·장비 프리셋을 쓰고, 프리셋의 드론 총이 메시에 있는 본에 붙는다. */
bool FPDDroneBlueprintTest::RunTest(const FString& Parameters)
{
	UClass* DroneClass = LoadClass<APDDrone>(nullptr, TEXT("/Game/PADO/AI/BluePrints/Drone/BP_PDDrone.BP_PDDrone_C"));
	if (!TestNotNull(TEXT("BP_PDDrone loads"), DroneClass)) return false;
	const APDDrone* Drone = GetDefault<APDDrone>(DroneClass);
	const USkeletalMeshComponent* Body = Drone->GetMesh();
	if (!TestNotNull(TEXT("Drone body uses a mesh"), Body ? Body->GetSkeletalMeshAsset() : nullptr)) return false;
	TestEqual(TEXT("Pack drone mesh"), Body->GetSkeletalMeshAsset()->GetName(), FString(TEXT("SKM_AerisDrone")));
	TestTrue(TEXT("Mesh has the eye socket"), Body->DoesSocketExist(TEXT("laser")));
	// 조절 값은 C++ 클래스가 아니라 BP 자식의 Class Defaults에서 바꾼다.
	TestTrue(TEXT("Drone uses the drone controller Blueprint"), Drone->AIControllerClass
		&& Drone->AIControllerClass->IsChildOf(APDDroneController::StaticClass())
		&& Drone->AIControllerClass.Get() != APDDroneController::StaticClass());
	const TSubclassOf<UGameplayAbility> Attack = Drone->GetAttackAbilityClass();
	TestTrue(TEXT("Drone uses the drone attack Blueprint"), Attack
		&& Attack->IsChildOf(UPDDroneAttackAbility::StaticClass()) && Attack.Get() != UPDDroneAttackAbility::StaticClass());

	const UPDAIEquipmentPreset* Preset = Drone->GetAIEquipmentComponent()->GetEquipmentPreset();
	if (!TestNotNull(TEXT("Equipment preset"), Preset) || !TestNotNull(TEXT("Primary weapon"), Preset->PrimaryWeapon.Get())) return false;
	const UPDItemDefinition* Gun = Preset->PrimaryWeapon;
	TestEqual(TEXT("Drone-only gun"), Gun->ItemId.ToString(), FString(TEXT("Item.Id.Weapon.Drone.Gun")));
	TestTrue(TEXT("The gun's holder bone exists on the drone mesh"), Body->DoesSocketExist(Gun->Presentation.HolderSocketNameOverride));
	TestNotNull(TEXT("The gun is a fire action"), Cast<UPDFireActionDefinition>(Gun->UseAction));
	TestNotNull(TEXT("Default StateTree loads"), LoadObject<UStateTree>(nullptr, TEXT("/Game/PADO/AI/StateTree/ST_Drone.ST_Drone")));
	TestEqual(TEXT("Mesh runs an anim blueprint"), Body->GetAnimationMode(), EAnimationMode::AnimationBlueprint);
	TestTrue(TEXT("The anim blueprint is the drone anim instance"),
		Body->AnimClass && Body->AnimClass->IsChildOf(UPDDroneAnimInstance::StaticClass()));

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDDrone* Spawned = World->SpawnActorDeferred<APDDrone>(DroneClass, FTransform(FVector(0.0f, 0.0f, 300.0f)), nullptr,
		nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("BP_PDDrone spawns"), Spawned)) return false;
	Spawned->AutoPossessAI = EAutoPossessAI::Disabled;
	Spawned->FinishSpawning(FTransform(FVector(0.0f, 0.0f, 300.0f)));
	TestNotNull(TEXT("Spawned drone runs the drone anim instance"), Cast<UPDDroneAnimInstance>(Spawned->GetMesh()->GetAnimInstance()));
	TestTrue(TEXT("Saved search light loads as the shared search light"),
		Spawned->GetSearchLight()->GetClass()->IsChildOf(UPDSearchLightComponent::StaticClass()));
	TestEqual(TEXT("Search light shines from the eye socket"), Spawned->GetSearchLight()->GetAttachSocketName(), FName(TEXT("laser")));
	TestTrue(TEXT("The saved beam is the search light's beam"), Spawned->GetSearchLight()->GetBeam() == Spawned->GetSearchBeam());
	const UStaticMeshComponent* SpawnedBeam = Spawned->GetSearchBeam();
	TestTrue(TEXT("Beam uses the engine cone"), SpawnedBeam->GetStaticMesh() && SpawnedBeam->GetStaticMesh()->GetName() == TEXT("Cone"));
	const UMaterialInstanceDynamic* BeamMaterial = Cast<UMaterialInstanceDynamic>(SpawnedBeam->GetMaterial(0));
	FLinearColor BeamColor = FLinearColor::Black;
	TestTrue(TEXT("Each drone gets its own beam material with a color"), BeamMaterial && BeamMaterial->GetVectorParameterValue(
		FHashedMaterialParameterInfo(UPDSearchLightComponent::BeamColorParameter), BeamColor));
	TestTrue(TEXT("Beam starts with the light color"), BeamColor.Equals(Spawned->GetSearchLight()->GetLightColor(), 0.03f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDroneMaxHealthTest, "PADO.AI.Drone.MaxHealth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 서버는 BP에서 정한 최대 체력을 한 번 넣고 체력을 가득 채운다. 피해 뒤 다시 채우지 않는다. */
bool FPDDroneMaxHealthTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDDrone* Drone = World->SpawnActorDeferred<APDDrone>(APDDrone::StaticClass(), FTransform(FVector(0.0f, 0.0f, 300.0f)),
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	FFloatProperty* MaxHealthProperty = FindFProperty<FFloatProperty>(APDDrone::StaticClass(), TEXT("MaxHealth"));
	if (!TestNotNull(TEXT("Drone"), Drone) || !TestNotNull(TEXT("MaxHealth is a class default"), MaxHealthProperty)) return false;
	MaxHealthProperty->SetPropertyValue_InContainer(Drone, 250.0f);
	Drone->AutoPossessAI = EAutoPossessAI::Disabled;
	Drone->FinishSpawning(FTransform(FVector(0.0f, 0.0f, 300.0f)));
	APDDroneController* Controller = World->SpawnActor<APDDroneController>();
	Controller->SetSkipStateTreeStartForTests(true);
	Controller->Possess(Drone);
	Drone->DispatchBeginPlay();
	UPDAbilitySystemComponent* ASC = Drone->GetPDAbilitySystemComponent();
	if (!TestNotNull(TEXT("Drone ability system"), ASC)) return false;
	TestEqual(TEXT("Max health from the drone defaults"),
		ASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute()), 250.0f);
	TestEqual(TEXT("Health starts full"), ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 250.0f);
	ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 120.0f);
	Controller->UnPossess();
	Controller->Possess(Drone);
	TestEqual(TEXT("A later possession does not refill health"),
		ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 120.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDroneSearchLightTest, "PADO.AI.Drone.SearchLight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 탐조등이 바라보는 방향을 따라가고(각도 보정·상하 제한 포함), 무기를 펼치면 경계 색으로 바뀌며, 죽으면 꺼진다.
 * 대역: 바라보는 방향은 컨트롤러 회전을 직접 정하고, 갱신 함수를 직접 부른다. 범위 밖: 화면에서 보이는 밝기와 퍼짐.
 */
bool FPDDroneSearchLightTest::RunTest(const FString& Parameters)
{
	const FRotator Swept = UPDSearchLightComponent::ComputeAimRotation(FRotator(350.0f, 170.0f, 0.0f), FRotator(-5.0f, 0.0f, 0.0f),
		20.0f, -75.0f, 20.0f);
	TestTrue(TEXT("Offset and sweep add to the look direction across the axis wrap"),
		Swept.Equals(FRotator(-15.0f, -170.0f, 0.0f), 0.01f));

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDDroneController* Controller = nullptr;
	APDDrone* Drone = PDDroneTests::SpawnDrone(*World, FVector(0.0f, 0.0f, 300.0f), Controller);
	if (!TestNotNull(TEXT("Drone"), Drone)) return false;
	UPDSearchLightComponent* Light = Drone->GetSearchLight();
	if (!TestNotNull(TEXT("Search light"), Light)) return false;
	TestFalse(TEXT("Search light casts no shadows by default"), Light->CastShadows);
	TestEqual(TEXT("Volumetric fog does not draw the beam"), Light->VolumetricScatteringIntensity, 0.0f);
	UStaticMeshComponent* Beam = Drone->GetSearchBeam();
	if (!TestNotNull(TEXT("Search beam"), Beam)) return false;
	TestTrue(TEXT("Beam turns with the search light"), Beam->GetAttachParent() == Light && Light->GetBeam() == Beam);
	TestTrue(TEXT("Beam is shaped from the light cone"), Beam->GetRelativeTransform().Equals(
		UPDSearchLightComponent::ComputeBeamTransform(Light->OuterConeAngle, Light->BeamLength, Light->BeamWidthScale), 0.01f));
	TestFalse(TEXT("Beam never collides"), Beam->IsCollisionEnabled());
	const FTransform Shape = UPDSearchLightComponent::ComputeBeamTransform(18.0f, 1500.0f, 1.0f);
	TestTrue(TEXT("Cone apex sits on the light"), Shape.TransformPosition(FVector(0.0f, 0.0f, 50.0f)).Equals(FVector::ZeroVector, 0.1f));
	TestTrue(TEXT("Cone base center is the beam length ahead"),
		Shape.TransformPosition(FVector(0.0f, 0.0f, -50.0f)).Equals(FVector(1500.0f, 0.0f, 0.0f), 0.1f));
	const FVector Rim = Shape.TransformPosition(FVector(50.0f, 0.0f, -50.0f));
	TestTrue(TEXT("Cone base radius matches the light cone"), FMath::IsNearlyEqual(
		FVector(0.0f, Rim.Y, Rim.Z).Size(), FMath::Tan(FMath::DegreesToRadians(18.0f)) * 1500.0f, 0.5f));
	auto Update = [Drone](const int32 Steps)
	{
		for (int32 Index = 0; Index < Steps; ++Index) Drone->UpdateSearchLight(0.1f);
	};
	Light->SweepYaw = 0.0f;
	Controller->SetControlRotation(FRotator(-30.0f, 90.0f, 0.0f));
	Update(30);
	TestTrue(TEXT("Search light is on while alive"), Light->IsVisible());
	TestTrue(TEXT("Beam is on while alive"), Beam->IsVisible());
	TestTrue(TEXT("Search light follows the look direction"),
		Light->GetComponentRotation().Equals(FRotator(-30.0f, 90.0f, 0.0f), 0.5f));
	Light->AimOffset = FRotator(-10.0f, 0.0f, 0.0f);
	Update(30);
	TestTrue(TEXT("Aim offset tilts the search light"),
		Light->GetComponentRotation().Equals(FRotator(-40.0f, 90.0f, 0.0f), 0.5f));
	Controller->SetControlRotation(FRotator(-89.0f, 90.0f, 0.0f));
	Update(40);
	TestTrue(TEXT("Search light stops at the lowest pitch"),
		FMath::IsNearlyEqual(Light->GetComponentRotation().Pitch, Light->MinPitch, 0.5f));

	TestTrue(TEXT("Patrol color"), Light->GetLightColor().Equals(Light->NormalColor, 0.03f));
	Drone->SetWeaponDeployed(true);
	Update(40);
	TestTrue(TEXT("Combat color while the weapon is out"), Light->GetLightColor().Equals(Light->AlertColor, 0.03f));
	Drone->SetWeaponDeployed(false);
	Update(40);
	TestTrue(TEXT("Patrol color again after folding the weapon"), Light->GetLightColor().Equals(Light->NormalColor, 0.03f));

	Drone->GetHealthComponent()->Kill(nullptr, nullptr);
	Update(1);
	TestFalse(TEXT("Search light turns off on death"), Light->IsVisible());
	TestFalse(TEXT("Beam turns off on death"), Beam->IsVisible());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDroneRecoveryTest, "PADO.AI.Drone.Recovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 교전 비행으로 내비메시 밖에 나간 뒤 경로가 필요하면 마지막 내비메시 자리로 곧장 날아 돌아가고,
 * 돌아오면 하던 이동을 다시 요청한다. 밖에 있는 동안 수색 시간은 흐르지 않는다.
 * 대역: 내비메시 투영은 X < 500 영역만 내비메시로 보는 함수다(시험 월드에는 NavMesh가 없다). 범위 밖: 실제 경로·비행.
 */
bool FPDDroneRecoveryTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDDroneController* Controller = nullptr;
	APDDrone* Drone = PDDroneTests::SpawnDrone(*World, FVector(0.0f, 0.0f, 300.0f), Controller);
	if (!TestNotNull(TEXT("Drone"), Drone)) return false;
	Controller->NavProjectionForTests = [](const FVector& Point, const FVector& Extent, FVector& OutLocation)
	{
		if (Point.X < 500.0f) { OutLocation = FVector(Point.X, Point.Y, 0.0f); return true; }
		// 넓게 찾으면 가장 가까운 내비메시 가장자리를 준다.
		if (Extent.X >= 1000.0f && Point.X - Extent.X < 500.0f) { OutLocation = FVector(450.0f, Point.Y, 0.0f); return true; }
		return false;
	};
	auto Step = [Controller](const int32 Steps)
	{
		for (int32 Index = 0; Index < Steps; ++Index) Controller->UpdateDecision(TArray<AActor*>(), 0.1f);
	};

	Step(1);
	TestTrue(TEXT("Starts on the navmesh"), Controller->bOnNavMesh);
	TestTrue(TEXT("Remembers where it was on the navmesh"),
		Controller->bHasLastNavigable && Controller->LastNavigableLocation.Equals(FVector::ZeroVector, 1.0f));

	// 교전 비행으로 내비메시 밖에 나갔다.
	Drone->SetActorLocation(FVector(1500.0f, 0.0f, 300.0f));
	Step(1);
	TestFalse(TEXT("Knows it left the navmesh"), Controller->bOnNavMesh);
	TestTrue(TEXT("Patrol recovers instead of requesting a path"), Controller->bRecovering);
	TestTrue(TEXT("Recovery heads for the last navmesh spot"), Controller->RecoveryGoal.Equals(FVector::ZeroVector, 1.0f));
	Drone->ConsumeMovementInputVector();
	Controller->Tick(0.1f);
	const FVector Input = Drone->GetPendingMovementInputVector();
	TestTrue(TEXT("Flies straight back"), Input.X < -0.9f && FMath::Abs(Input.Y) < 0.1f);

	// 밖에 있는 동안 수색은 시간을 세지 않는다.
	Controller->TargetSensing->RememberNoise(FVector(100.0f, 0.0f, 0.0f));
	Step(1);
	TestTrue(TEXT("Search starts"), Controller->EnterStateTreeBehavior(EPDDroneBehavior::Search));
	Step(20);
	TestTrue(TEXT("Search keeps recovering off the navmesh"), Controller->bRecovering);
	TestFalse(TEXT("Search does not treat the failed path as arrival"), Controller->bSearchApproachDone);
	TestEqual(TEXT("Search time does not run off the navmesh"), Controller->SearchElapsed, 0.0f);

	// 돌아오면 복귀를 끝내고 수색 이동을 다시 요청한다(시험 월드에서는 경로가 없어 바로 끝나 그 자리를 살핀다).
	Drone->SetActorLocation(FVector(100.0f, 0.0f, 300.0f));
	Step(2);
	TestFalse(TEXT("Recovery ends back on the navmesh"), Controller->bRecovering);
	TestTrue(TEXT("Search continues after recovery"), Controller->bSearchApproachDone);

	// 기억한 자리가 없으면 가장 가까운 내비메시로 간다.
	Controller->bHasLastNavigable = false;
	Drone->SetActorLocation(FVector(1500.0f, 0.0f, 300.0f));
	Controller->BeginSearch(FVector(100.0f, 0.0f, 0.0f));
	Step(1);
	TestTrue(TEXT("Unknown way back finds the nearest navmesh"),
		Controller->bRecovering && Controller->RecoveryGoal.Equals(FVector(450.0f, 0.0f, 0.0f), 1.0f));

	// 내비메시가 없는 레벨에서는 돌아갈 곳도 없으므로 복귀하지 않는다.
	Controller->NavProjectionForTests = nullptr;
	Controller->bRecovering = false;
	Step(1);
	TestTrue(TEXT("Without navmesh data the drone does not try to recover"), Controller->bOnNavMesh && !Controller->bRecovering);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDroneHitBodyTest, "PADO.AI.Drone.HitBody",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 플레이어 총알은 캡슐을 지나 메시의 물리 바디나 보조 히트박스에 맞는다. 조준 판정은 막은 컴포넌트가 Pawn이어야 대상으로 본다.
 * 보조 히트박스는 총알만 막고(이동·시야·카메라 무시), 죽으면 꺼진다. 드론·센트리 공용 몸이라 센트리도 같다.
 */
bool FPDDroneHitBodyTest::RunTest(const FString& Parameters)
{
	const APDDrone* Default = GetDefault<APDDrone>();
	const USkeletalMeshComponent* Body = Default->GetMesh();
	if (!TestNotNull(TEXT("Drone body"), Body)) return false;
	TestEqual(TEXT("Body is a Pawn target"), Body->GetCollisionObjectType(), ECC_Pawn);
	TestEqual(TEXT("Body blocks bullets"), Body->GetCollisionResponseToChannel(PDCollisionChannel::Weapon), ECR_Block);
	TestEqual(TEXT("Capsule lets bullets through"),
		Default->GetCapsuleComponent()->GetCollisionResponseToChannel(PDCollisionChannel::Weapon), ECR_Ignore);

	const USphereComponent* DefaultAssist = Default->GetHitAssist();
	if (!TestNotNull(TEXT("Hit assist"), DefaultAssist)) return false;
	TestEqual(TEXT("Hit assist only answers queries"), DefaultAssist->GetCollisionEnabled(), ECollisionEnabled::QueryOnly);
	TestEqual(TEXT("Hit assist blocks bullets"), DefaultAssist->GetCollisionResponseToChannel(PDCollisionChannel::Weapon), ECR_Block);
	TestEqual(TEXT("Hit assist does not block bodies"), DefaultAssist->GetCollisionResponseToChannel(ECC_Pawn), ECR_Ignore);
	TestEqual(TEXT("Hit assist does not block sight"), DefaultAssist->GetCollisionResponseToChannel(ECC_Visibility), ECR_Ignore);
	TestEqual(TEXT("Hit assist does not block the camera"), DefaultAssist->GetCollisionResponseToChannel(ECC_Camera), ECR_Ignore);
	TestTrue(TEXT("Gun targeting (Pawn targets) counts a bullet on the hit assist as a hit"), PDTargetingCollision::IsTargetObjectType(
		DefaultAssist, FCollisionObjectQueryParams(TArray<TEnumAsByte<EObjectTypeQuery>>{ UEngineTypes::ConvertToObjectType(ECC_Pawn) })));

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDDroneController* Controller = nullptr;
	const FVector Location(0.0f, 0.0f, 300.0f);
	APDDrone* Drone = PDDroneTests::SpawnDrone(*World, Location, Controller);
	if (!TestNotNull(TEXT("Drone"), Drone)) return false;
	const FVector Start = Location - FVector(500.0f, 0.0f, 0.0f);
	const FVector End = Location + FVector(500.0f, 0.0f, 0.0f);
	FHitResult Hit;
	const bool bHit = World->LineTraceSingleByChannel(Hit, Start, End, PDCollisionChannel::Weapon);
	TestTrue(TEXT("A bullet through the drone stops on the hit assist"), bHit && Hit.GetComponent() == Drone->GetHitAssist());
	TestTrue(TEXT("The bullet hits the drone actor"), bHit && Hit.GetActor() == Drone);

	TestTrue(TEXT("Death succeeds"), Drone->GetHealthComponent()->Kill(nullptr, nullptr));
	FHitResult AfterDeath;
	World->LineTraceSingleByChannel(AfterDeath, Start, End, PDCollisionChannel::Weapon);
	TestTrue(TEXT("A dead drone's hit assist no longer stops bullets"), AfterDeath.GetComponent() != Drone->GetHitAssist());
	return true;
}

#endif
