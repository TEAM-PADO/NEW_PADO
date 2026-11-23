#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AI/PDAIAim.h"
#include "AI/Components/PDAITargetSensingComponent.h"
#include "AI/Components/PDAIWeaponControlComponent.h"
#include "AI/Drone/PDDroneAnimInstance.h"
#include "AI/GunAI/PDAIVolleyAttackAbility.h"
#include "AI/GunAI/PDSearchLightComponent.h"
#include "AI/RangedEnemy/Equipment/PDAIEquipmentComponent.h"
#include "AI/RangedEnemy/Equipment/PDAIEquipmentPreset.h"
#include "AI/Sentry/PDSentry.h"
#include "AI/Sentry/PDSentryController.h"
#include "StateTree.h"
#include "Components/StateTreeComponent.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "AbilitySystem/Targeting/PDSelfTargeting.h"
#include "Character/PDHealthComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Fragment/PDConsumeMagazineAmmoFragment.h"
#include "Item/PDWorldItemActor.h"
#include "Item/Tag/PDItemGameplayTags.h"
#include "TPSCharacterBase.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDItemTestUtils.h"
#include "Tests/PDTestWorldUtils.h"

namespace PDSentryTests
{
	/** 빙의(StateTree 시작 없음)와 BeginPlay를 거친 센트리. 컨트롤러 판단은 시험이 직접 부른다. */
	APDSentry* SpawnSentry(UWorld& World, const FTransform& Transform, APDSentryController*& OutController,
		const bool bHolderSocket = false)
	{
		APDSentry* Sentry = World.SpawnActorDeferred<APDSentry>(APDSentry::StaticClass(), Transform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Sentry) return nullptr;
		Sentry->AutoPossessAI = EAutoPossessAI::Disabled;
		Sentry->FinishSpawning(Transform);
		OutController = World.SpawnActor<APDSentryController>();
		if (!OutController) return nullptr;
		OutController->SetSkipStateTreeStartForTests(true);
		OutController->Possess(Sentry);
		if (bHolderSocket && !PDCharacterTestUtils::ConfigureHolderSocket(Sentry)) return nullptr;
		Sentry->DispatchBeginPlay();
		return Sentry;
	}

	bool IsAttackActive(const APDSentry& Sentry)
	{
		const UPDAbilitySystemComponent* ASC = Sentry.GetPDAbilitySystemComponent();
		const FGameplayAbilitySpec* Spec = ASC ? ASC->FindAbilitySpecFromClass(Sentry.GetAttackAbilityClass()) : nullptr;
		return Spec && Spec->IsActive();
	}

	/** 컨트롤러가 포탑 목표를 주고 포탑이 그만큼 돈다. Tick 순서는 실제와 같다(컨트롤러 → 몸). */
	void RunTurret(APDSentryController& Controller, APDSentry& Sentry, const float Seconds, const float Step = 0.05f)
	{
		for (int32 Index = 0; Index < FMath::RoundToInt(Seconds / Step); ++Index)
		{
			Controller.Tick(Step);
			Sentry.UpdateTurret(Step);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSentryTurretMathTest, "PADO.AI.Sentry.Turret.Math",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 포탑 허용 범위 자르기와 속도 한계 회전. 월드 없이 값만 본다. */
bool FPDSentryTurretMathTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Free turret keeps any yaw and only wraps it"),
		APDSentry::ClampTurretRotation(FRotator(10.0f, 200.0f, 0.0f), 360.0f, -45.0f, 45.0f).Equals(FRotator(10.0f, -160.0f, 0.0f), 0.01f));
	TestTrue(TEXT("A limited arc and the pitch limits clamp the target"),
		APDSentry::ClampTurretRotation(FRotator(-80.0f, 120.0f, 0.0f), 180.0f, -45.0f, 45.0f).Equals(FRotator(-45.0f, 90.0f, 0.0f), 0.01f));

	TestTrue(TEXT("Yaw turns at most the traverse speed"),
		APDSentry::StepTurretRotation(FRotator::ZeroRotator, FRotator(0.0f, 90.0f, 0.0f), 90.0f, 60.0f, 0.1f, true).Equals(FRotator(0.0f, 9.0f, 0.0f), 0.01f));
	TestTrue(TEXT("Pitch turns at most the elevation speed"),
		APDSentry::StepTurretRotation(FRotator::ZeroRotator, FRotator(30.0f, 0.0f, 0.0f), 90.0f, 60.0f, 0.1f, true).Equals(FRotator(6.0f, 0.0f, 0.0f), 0.01f));
	TestTrue(TEXT("A close target is reached without overshoot"),
		APDSentry::StepTurretRotation(FRotator::ZeroRotator, FRotator(-2.0f, 5.0f, 0.0f), 90.0f, 60.0f, 0.1f, true).Equals(FRotator(-2.0f, 5.0f, 0.0f), 0.01f));
	TestTrue(TEXT("A free turret takes the short way across the back"),
		APDSentry::StepTurretRotation(FRotator(0.0f, 170.0f, 0.0f), FRotator(0.0f, -170.0f, 0.0f), 90.0f, 60.0f, 0.1f, true).Equals(FRotator(0.0f, 179.0f, 0.0f), 0.01f));
	TestTrue(TEXT("A limited turret turns through the front, never the blocked back"),
		APDSentry::StepTurretRotation(FRotator(0.0f, 80.0f, 0.0f), FRotator(0.0f, -80.0f, 0.0f), 90.0f, 60.0f, 0.1f, false).Equals(FRotator(0.0f, 71.0f, 0.0f), 0.01f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSentryBodyTest, "PADO.AI.Sentry.Body",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 몸은 공중에 놓아도 떨어지지 않고 넉백을 받지 않는다. 포탑은 속도 한계로 돌고, 배치 방향 기준 허용 폭을 넘지 않으며,
 * 시야·탐조등·메시가 포탑을 따른다. 경계 중이면 경계 색이고, 죽으면 포탑이 멈춘다.
 * 대역: 이동 컴포넌트와 포탑·탐조등 갱신을 직접 부른다. 범위 밖: 화면에서 보이는 모습(PIE).
 */
bool FPDSentryBodyTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDSentryController* Controller = nullptr;
	const FVector Start(0.0f, 0.0f, 500.0f);
	APDSentry* Sentry = PDSentryTests::SpawnSentry(*World, FTransform(FRotator(0.0f, 90.0f, 0.0f), Start), Controller);
	if (!TestNotNull(TEXT("Sentry"), Sentry)) return false;
	UCharacterMovementComponent* Movement = Sentry->GetCharacterMovement();
	TestEqual(TEXT("Sentry has no movement mode"), Movement->MovementMode.GetValue(), MOVE_None);
	TestTrue(TEXT("Placeholder gun stays deployed"), Sentry->IsWeaponDeployed());

	Sentry->LaunchCharacter(FVector(800.0f, 0.0f, 600.0f), true, true);
	for (int32 Index = 0; Index < 10; ++Index)
	{
		++GFrameCounter;
		Movement->TickComponent(0.1f, LEVELTICK_All, nullptr);
	}
	TestTrue(TEXT("Sentry neither falls nor is launched"), Sentry->GetActorLocation().Equals(Start, 0.1f));
	TestTrue(TEXT("Sentry gains no velocity"), Sentry->GetVelocity().IsNearlyZero());

	// 몸은 Yaw 90으로 놓였다. 배치 정면 기준 오른쪽 120도, 아래 20도를 목표로 준다.
	Sentry->SetTurretTargetWorld(FRotator(-20.0f, 210.0f, 0.0f));
	Sentry->UpdateTurret(0.5f);
	TestTrue(TEXT("Turret traverses at the limited speed"),
		Sentry->GetTurretLocalRotation().Equals(FRotator(-20.0f, Sentry->TraverseSpeed * 0.5f, 0.0f), 0.1f));
	Sentry->UpdateTurret(2.0f);
	TestTrue(TEXT("Turret reaches the target"), Sentry->HasTurretReachedTarget(0.1f));
	TestTrue(TEXT("Look direction is the turret in world space"),
		Sentry->GetLookRotation().Equals(FRotator(-20.0f, -150.0f, 0.0f), 0.1f));
	FVector Eye;
	FRotator EyeRotation;
	Sentry->GetActorEyesViewPoint(Eye, EyeRotation);
	TestTrue(TEXT("Sight follows the turret"), EyeRotation.Equals(Sentry->GetLookRotation(), 0.1f));
	const FQuat ExpectedMesh = FQuat(FVector::UpVector, FMath::DegreesToRadians(120.0f)) * Sentry->MeshBaseTransform.GetRotation();
	TestTrue(TEXT("Placeholder mesh turns with the turret"),
		Sentry->GetMesh()->GetRelativeRotation().Quaternion().Equals(ExpectedMesh, 0.001f));
	TestTrue(TEXT("Gun aim reference turns with the mesh"),
		FMath::IsNearlyEqual(FRotator::NormalizeAxis(Sentry->GetAimReferenceRotation().Yaw), -150.0f, 0.1f));

	// 벽에 붙인 포탑: 앞쪽 180도만 돈다.
	Sentry->YawArc = 180.0f;
	Sentry->SetTurretTargetLocal(FRotator(0.0f, 170.0f, 0.0f));
	TestTrue(TEXT("Target is clamped to the arc"), FMath::IsNearlyEqual(Sentry->GetTurretTargetLocal().Yaw, 90.0f, 0.01f));
	Sentry->UpdateTurret(3.0f);
	TestTrue(TEXT("Turret stops at the arc edge"), FMath::IsNearlyEqual(Sentry->GetTurretLocalRotation().Yaw, 90.0f, 0.1f));
	Sentry->SetTurretTargetLocal(FRotator(0.0f, -90.0f, 0.0f));
	Sentry->UpdateTurret(1.0f);
	TestTrue(TEXT("Limited turret swings through the front"),
		FMath::IsNearlyEqual(Sentry->GetTurretLocalRotation().Yaw, 90.0f - Sentry->TraverseSpeed, 0.1f));

	UPDSearchLightComponent* Light = Sentry->GetSearchLight();
	if (!TestNotNull(TEXT("Search light"), Light)) return false;
	TestEqual(TEXT("The turret sweeps, not the light"), Light->SweepYaw, 0.0f);
	auto UpdateLight = [Sentry](const int32 Steps)
	{
		for (int32 Index = 0; Index < Steps; ++Index) Sentry->UpdateSearchLight(0.1f);
	};
	UpdateLight(40);
	TestTrue(TEXT("Search light follows the turret"), Light->GetComponentRotation().Equals(Sentry->GetLookRotation(), 0.5f));
	TestTrue(TEXT("Normal color while scanning"), Light->GetLightColor().Equals(Light->NormalColor, 0.03f));
	Sentry->SetAlerted(true);
	UpdateLight(40);
	TestTrue(TEXT("Alert color while alerted"), Light->GetLightColor().Equals(Light->AlertColor, 0.03f));

	TestTrue(TEXT("Death succeeds"), Sentry->GetHealthComponent()->Kill(nullptr, nullptr));
	const FRotator AtDeath = Sentry->GetTurretLocalRotation();
	Sentry->SetTurretTargetLocal(FRotator(0.0f, 45.0f, 0.0f));
	Sentry->UpdateTurret(1.0f);
	TestTrue(TEXT("A dead turret does not turn"), Sentry->GetTurretLocalRotation().Equals(AtDeath, 0.01f));
	UpdateLight(1);
	TestFalse(TEXT("Search light turns off on death"), Light->IsVisible());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSentryBehaviorTest, "PADO.AI.Sentry.Behavior",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 경계 훑기(좌우 끝·멈춤) → 발견(연속 목격) → 교전(포탑이 표적을 겨눔·사격 능력·경계 색) → 시야 상실 유예 → 경계(마지막 목격 위치)
 * → 경계 종료 → 경계 훑기, 소음 경계, 사망 정지.
 * 대역: 보이는 대상 목록을 직접 넣는다(지각·시야 검사는 공용 감지 시험이 본다). 범위 밖: StateTree 배선(PADO.AI.Sentry.StateTree).
 */
bool FPDSentryBehaviorTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDSentryController* Controller = nullptr;
	APDSentry* Sentry = PDSentryTests::SpawnSentry(*World, FTransform(FVector(0.0f, 0.0f, 100.0f)), Controller);
	// 배치 정면(+X)의 왼쪽 옆(+Y)에 선다. 훑기 끝(±60도) 밖이다.
	ATPSCharacterBase* Player = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0.0f, 800.0f, 90.0f));
	if (!TestNotNull(TEXT("Sentry"), Sentry) || !TestNotNull(TEXT("Player"), Player)) return false;
	const TArray<AActor*> Seen = {Player};
	const TArray<AActor*> Nobody;
	auto Step = [Controller](const TArray<AActor*>& Visible, const int32 Steps)
	{
		for (int32 Index = 0; Index < Steps; ++Index) Controller->UpdateDecision(Visible, 0.1f);
	};

	TestEqual(TEXT("Sentry starts scanning"), Controller->GetBehavior(), EPDSentryBehavior::Idle);
	TestFalse(TEXT("Not alerted while scanning"), Sentry->IsAlerted());
	PDSentryTests::RunTurret(*Controller, *Sentry, 0.1f);
	TestTrue(TEXT("Scan heads for one end at the scan height"),
		Sentry->GetTurretTargetLocal().Equals(FRotator(Controller->ScanPitch, Controller->ScanHalfAngle, 0.0f), 0.01f));
	// 끝까지 가는 시간 + 멈춤 + 조금 더.
	const float ScanSpeed = Sentry->TraverseSpeed * Controller->ScanSpeedScale;
	PDSentryTests::RunTurret(*Controller, *Sentry, Controller->ScanHalfAngle / ScanSpeed + Controller->ScanPauseSeconds + 0.5f);
	TestTrue(TEXT("After the pause the scan turns to the other end"),
		FMath::IsNearlyEqual(Sentry->GetTurretTargetLocal().Yaw, -Controller->ScanHalfAngle, 0.01f));
	TestTrue(TEXT("The turret is on its way back"), Sentry->GetTurretLocalRotation().Yaw < Controller->ScanHalfAngle - 1.0f);

	Step(Seen, 2);
	TestFalse(TEXT("A short glimpse does not start combat"), Controller->HasTransitionSignal(EPDSentryTransitionSignal::CombatRequested));
	Step(Seen, 3);
	TestTrue(TEXT("Continuous sight requests combat"), Controller->HasTransitionSignal(EPDSentryTransitionSignal::CombatRequested));

	TestTrue(TEXT("Combat starts"), Controller->EnterStateTreeBehavior(EPDSentryBehavior::Combat));
	TestEqual(TEXT("The seen player is the target"), Controller->GetCurrentTarget(), static_cast<AActor*>(Player));
	TestTrue(TEXT("Alerted in combat"), Sentry->IsAlerted());
	Step(Seen, 1);
	TestTrue(TEXT("Target is visible"), Controller->IsTargetVisible());
	TestTrue(TEXT("Attack ability runs while the target is visible"), PDSentryTests::IsAttackActive(*Sentry));
	PDSentryTests::RunTurret(*Controller, *Sentry, 0.05f);
	FVector Eye;
	FRotator EyeRotation;
	Sentry->GetActorEyesViewPoint(Eye, EyeRotation);
	const FRotator ToPlayer = (PDAIAim::GetPoint(*Player, NAME_None) - Eye).Rotation();
	TestTrue(TEXT("Turret aims at the target"), Sentry->GetTurretTargetLocal().Equals(FRotator(ToPlayer.Pitch, ToPlayer.Yaw, 0.0f), 0.5f));

	Step(Nobody, 5);
	TestFalse(TEXT("A short loss of sight keeps combat"), Controller->HasTransitionSignal(EPDSentryTransitionSignal::TargetLost));
	Step(Nobody, 6);
	TestTrue(TEXT("Loss of sight past the grace raises an alert"), Controller->HasTransitionSignal(EPDSentryTransitionSignal::TargetLost));
	TestFalse(TEXT("Attack stops when the target is lost"), PDSentryTests::IsAttackActive(*Sentry));

	TestTrue(TEXT("Alert starts"), Controller->EnterStateTreeBehavior(EPDSentryBehavior::Alert));
	TestTrue(TEXT("Alert watches the last seen location"), Controller->GetAlertLocation().Equals(Player->GetActorLocation(), 1.0f));
	TestTrue(TEXT("Still alerted"), Sentry->IsAlerted());
	PDSentryTests::RunTurret(*Controller, *Sentry, 0.05f);
	Sentry->GetActorEyesViewPoint(Eye, EyeRotation);
	const float ToClueYaw = (Controller->GetAlertLocation() - Eye).Rotation().Yaw;
	TestTrue(TEXT("Turret turns toward the last seen location"),
		FMath::Abs(FRotator::NormalizeAxis(Sentry->GetTurretTargetLocal().Yaw - ToClueYaw)) <= Controller->AlertSweepYaw + 0.1f);
	Step(Nobody, FMath::CeilToInt(Controller->AlertSeconds / 0.1f) + 2);
	TestTrue(TEXT("Alert time ends the alert"), Controller->HasTransitionSignal(EPDSentryTransitionSignal::AlertFinished));

	TestTrue(TEXT("Scan resumes"), Controller->EnterStateTreeBehavior(EPDSentryBehavior::Idle));
	TestNull(TEXT("Scanning clears the target"), Controller->GetCurrentTarget());
	TestFalse(TEXT("Not alerted after the alert"), Sentry->IsAlerted());

	const FVector Noise(500.0f, -500.0f, 0.0f);
	Controller->TargetSensing->RememberNoise(Noise);
	Step(Nobody, 1);
	TestTrue(TEXT("Hostile noise raises an alert"), Controller->HasTransitionSignal(EPDSentryTransitionSignal::AlertRequested));
	TestTrue(TEXT("Noise alert starts"), Controller->EnterStateTreeBehavior(EPDSentryBehavior::Alert));
	TestTrue(TEXT("Alert watches the noise"), Controller->GetAlertLocation().Equals(Noise, 1.0f));
	Step(Seen, 1);
	TestTrue(TEXT("Seeing a player while alerted requests combat at once"), Controller->HasTransitionSignal(EPDSentryTransitionSignal::CombatRequested));
	TestTrue(TEXT("Combat starts again"), Controller->EnterStateTreeBehavior(EPDSentryBehavior::Combat));
	Step(Seen, 1);

	TestTrue(TEXT("Death succeeds"), Sentry->GetHealthComponent()->Kill(nullptr, nullptr));
	TestEqual(TEXT("Death stops the sentry"), Controller->GetBehavior(), EPDSentryBehavior::Stopped);
	TestFalse(TEXT("Death stops the attack"), PDSentryTests::IsAttackActive(*Sentry));
	TestFalse(TEXT("A stopped sentry raises no transition"), Controller->HasTransitionSignal(EPDSentryTransitionSignal::CombatRequested));
	Step(Seen, 3);
	TestEqual(TEXT("A stopped sentry does not act"), Controller->GetBehavior(), EPDSentryBehavior::Stopped);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSentryAttackTest, "PADO.AI.Sentry.Attack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 포탑이 표적을 향하지 않으면 쏘지 않고, 향하면 공용 연발 능력으로 쏜다. 총알 방향은 표적이 아니라 포탑이 실제로 향한 방향이다.
 * 시험 무기: 몽타주 없는 30발 탄창, 자동 0.1초 간격, 자기 대상 판정. 대역: 표적·시야는 컨트롤러 값으로 직접 정하고 시간과 타이머만 진행한다.
 */
bool FPDSentryAttackTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDSentryController* Controller = nullptr;
	APDSentry* Sentry = PDSentryTests::SpawnSentry(*World, FTransform(FVector::ZeroVector), Controller, true);
	if (!TestNotNull(TEXT("Sentry with a test hand socket"), Sentry)) return false;

	UPDItemDefinition* Gun = PDItemTestUtils::MakeHeldItemDefinition(World, 30);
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
	UPDInventoryComponent* Inventory = Sentry->GetInventoryComponent();
	Inventory->SetCatalogOverride(Catalog);
	auto Snapshot = Inventory->MakeSnapshot();
	auto& Entry = Snapshot.Equipment.AddDefaulted_GetRef();
	Entry.SlotIndex = 0;
	Entry.Item = FPDItemInstance::MakeNew(Gun->ItemId, 1);
	Entry.Item.LoadedAmmo = 30;
	if (!TestTrue(*Error, Inventory->ServerApplySnapshot(Snapshot, Error))) return false;
	Inventory->ServerSelectEquipmentSlot(0);
	if (!TestNotNull(TEXT("Sentry holds the gun"), Sentry->GetWeaponControlComponent()->GetHeldWeapon())) return false;

	// 표적은 포탑 정면에서 왼쪽 90도에 있다.
	AActor* Target = World->SpawnActor<AActor>();
	USceneComponent* Root = NewObject<USceneComponent>(Target);
	Target->SetRootComponent(Root);
	Root->RegisterComponent();
	Target->SetActorLocation(FVector(0.0f, 600.0f, 0.0f));
	Controller->Behavior = EPDSentryBehavior::Combat;
	Controller->CurrentTarget = Target;
	Controller->bTargetVisible = true;

	TArray<float> Shots;
	UPDHeldItemComponent* HeldItems = Sentry->GetHeldItemComponent();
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

	// 시험 동안 포탑이 저절로 돌아가지 않게 아주 느리게 한다.
	const float Traverse = Sentry->TraverseSpeed;
	Sentry->TraverseSpeed = 1.0f;
	TestTrue(TEXT("Attack ability activates"), Sentry->GetWeaponControlComponent()->ActivateAttackAbility(Sentry->GetAttackAbilityClass()));
	Run(2.0f);
	TestEqual(TEXT("No shot while the turret faces away"), Shots.Num(), 0);
	TestFalse(TEXT("Facing check fails while the turret faces away"), Controller->IsFacingCurrentTarget(35.0f));

	Sentry->TraverseSpeed = Traverse;
	FVector Eye;
	FRotator EyeRotation;
	Sentry->GetActorEyesViewPoint(Eye, EyeRotation);
	Sentry->SetTurretTargetWorld((Target->GetActorLocation() - Eye).Rotation());
	Sentry->UpdateTurret(3.0f);
	TestTrue(TEXT("Facing check passes once the turret faces the target"), Controller->IsFacingCurrentTarget(5.0f));
	Run(2.0f);
	TestTrue(TEXT("The turret fires once it faces the target"), Shots.Num() > 0);

	// 포탑을 표적에서 3도 비튼다. 총알은 표적이 아니라 포탑 방향으로 나간다.
	Sentry->SetTurretTargetWorld((Target->GetActorLocation() - Eye).Rotation() + FRotator(0.0f, 3.0f, 0.0f));
	Sentry->UpdateTurret(1.0f);
	Controller->SetShotAim(0.0f, NAME_None);
	FVector ShotOrigin;
	FRotator ShotRotation;
	Controller->GetPlayerViewPoint(ShotOrigin, ShotRotation);
	TestTrue(TEXT("Shots follow the turret's actual aim"), ShotRotation.Equals(Sentry->GetLookRotation(), 0.01f));
	Controller->ClearShotAim();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSentryStateTreeTest, "PADO.AI.Sentry.StateTree",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 실제 ST_Sentry로 경계 훑기 → (소음) 경계 → (교전 요청) 교전 → (시야 상실) 경계 → (경계 종료) 경계 훑기, 사망 시 정지.
 * 대역: StateTree 컴포넌트를 직접 틱하고, 교전 요청은 컨트롤러에 직접 넣는다(시험 월드의 지각은 아무것도 보지 못한다).
 */
bool FPDSentryStateTreeTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	const FTransform Placement(FVector(0.0f, 0.0f, 100.0f));
	APDSentry* Sentry = World->SpawnActorDeferred<APDSentry>(APDSentry::StaticClass(), Placement, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("Sentry"), Sentry)) return false;
	Sentry->AutoPossessAI = EAutoPossessAI::Disabled;
	Sentry->FinishSpawning(Placement);
	APDSentryController* Controller = World->SpawnActor<APDSentryController>();
	Controller->Possess(Sentry);
	Sentry->DispatchBeginPlay();
	if (!TestTrue(TEXT("ST_Sentry starts on possession"), Controller->StateTreeAI->IsRunning())) return false;
	auto Tick = [Controller](const int32 Steps)
	{
		for (int32 Index = 0; Index < Steps; ++Index)
		{
			++GFrameCounter;
			Controller->StateTreeAI->TickComponent(0.1f, LEVELTICK_All, nullptr);
		}
	};

	Tick(3);
	TestEqual(TEXT("Starts scanning"), Controller->GetBehavior(), EPDSentryBehavior::Idle);
	Controller->TargetSensing->RememberNoise(FVector(300.0f, 0.0f, 0.0f));
	Tick(3);
	TestEqual(TEXT("Noise moves the scan to an alert"), Controller->GetBehavior(), EPDSentryBehavior::Alert);

	ATPSCharacterBase* Player = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(800.0f, 0.0f, 90.0f));
	if (!TestNotNull(TEXT("Player"), Player)) return false;
	Controller->RequestCombat(Player);
	Tick(3);
	TestEqual(TEXT("Combat request moves the alert to combat"), Controller->GetBehavior(), EPDSentryBehavior::Combat);
	TestEqual(TEXT("Combat targets the requested player"), Controller->GetCurrentTarget(), static_cast<AActor*>(Player));
	Tick(FMath::CeilToInt(Controller->LostSightGraceSeconds / 0.1f) + 4);
	TestEqual(TEXT("Unseen target moves combat to an alert"), Controller->GetBehavior(), EPDSentryBehavior::Alert);
	Tick(FMath::CeilToInt(Controller->AlertSeconds / 0.1f) + 6);
	TestEqual(TEXT("Finished alert returns to scanning"), Controller->GetBehavior(), EPDSentryBehavior::Idle);

	Sentry->GetHealthComponent()->Kill(nullptr, nullptr);
	TestEqual(TEXT("Death stops the sentry"), Controller->GetBehavior(), EPDSentryBehavior::Stopped);
	TestFalse(TEXT("Death stops the StateTree"), Controller->StateTreeAI->IsRunning());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSentryBlueprintTest, "PADO.AI.Sentry.Blueprint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 저장된 BP_PDSentry가 임시 외형(드론 메시·ABP)·시야 소켓·센트리 전용 총·탐조등 빛줄기를 쓰고, 조절용 BP 자식을 쓴다. */
bool FPDSentryBlueprintTest::RunTest(const FString& Parameters)
{
	UClass* SentryClass = LoadClass<APDSentry>(nullptr, TEXT("/Game/PADO/AI/BluePrints/Sentry/BP_PDSentry.BP_PDSentry_C"));
	if (!TestNotNull(TEXT("BP_PDSentry loads"), SentryClass)) return false;
	const APDSentry* Sentry = GetDefault<APDSentry>(SentryClass);
	const USkeletalMeshComponent* Body = Sentry->GetMesh();
	if (!TestNotNull(TEXT("Sentry body uses a mesh"), Body ? Body->GetSkeletalMeshAsset() : nullptr)) return false;
	TestTrue(TEXT("Mesh has the eye socket"), Body->DoesSocketExist(TEXT("laser")));
	TestTrue(TEXT("Sentry uses the sentry controller Blueprint"), Sentry->AIControllerClass
		&& Sentry->AIControllerClass->IsChildOf(APDSentryController::StaticClass())
		&& Sentry->AIControllerClass.Get() != APDSentryController::StaticClass());
	const TSubclassOf<UGameplayAbility> Attack = Sentry->GetAttackAbilityClass();
	TestTrue(TEXT("Sentry uses the sentry attack Blueprint"), Attack
		&& Attack->IsChildOf(UPDAIVolleyAttackAbility::StaticClass()) && Attack.Get() != UPDAIVolleyAttackAbility::StaticClass());

	const UPDAIEquipmentPreset* Preset = Sentry->GetAIEquipmentComponent()->GetEquipmentPreset();
	if (!TestNotNull(TEXT("Equipment preset"), Preset) || !TestNotNull(TEXT("Primary weapon"), Preset->PrimaryWeapon.Get())) return false;
	const UPDItemDefinition* Gun = Preset->PrimaryWeapon;
	TestEqual(TEXT("Sentry-only gun"), Gun->ItemId.ToString(), FString(TEXT("Item.Id.Weapon.Sentry.Gun")));
	TestTrue(TEXT("The gun's holder bone exists on the mesh"), Body->DoesSocketExist(Gun->Presentation.HolderSocketNameOverride));
	TestNotNull(TEXT("The gun is a fire action"), Cast<UPDFireActionDefinition>(Gun->UseAction));
	TestNotNull(TEXT("Default StateTree loads"), LoadObject<UStateTree>(nullptr, TEXT("/Game/PADO/AI/StateTree/ST_Sentry.ST_Sentry")));
	TestTrue(TEXT("Placeholder look runs the drone anim instance"),
		Body->AnimClass && Body->AnimClass->IsChildOf(UPDDroneAnimInstance::StaticClass()));

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	APDSentry* Spawned = World->SpawnActorDeferred<APDSentry>(SentryClass, FTransform(FVector(0.0f, 0.0f, 100.0f)), nullptr,
		nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("BP_PDSentry spawns"), Spawned)) return false;
	Spawned->AutoPossessAI = EAutoPossessAI::Disabled;
	Spawned->FinishSpawning(FTransform(FVector(0.0f, 0.0f, 100.0f)));
	TestEqual(TEXT("Search light shines from the eye socket"), Spawned->GetSearchLight()->GetAttachSocketName(), FName(TEXT("laser")));
	const UStaticMeshComponent* Beam = Spawned->GetSearchBeam();
	TestTrue(TEXT("Beam uses the engine cone"), Beam->GetStaticMesh() && Beam->GetStaticMesh()->GetName() == TEXT("Cone"));
	const UMaterialInstanceDynamic* BeamMaterial = Cast<UMaterialInstanceDynamic>(Beam->GetMaterial(0));
	FLinearColor BeamColor = FLinearColor::Black;
	TestTrue(TEXT("Each sentry gets its own beam material with a color"), BeamMaterial && BeamMaterial->GetVectorParameterValue(
		FHashedMaterialParameterInfo(UPDSearchLightComponent::BeamColorParameter), BeamColor));
	return true;
}

#endif
