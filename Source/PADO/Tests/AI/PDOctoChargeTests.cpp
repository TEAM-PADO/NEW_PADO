#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/AI/PDOctoTestUtils.h"
#include "AI/Boss/Octo/PDOcto.h"
#include "AI/Boss/Octo/PDOctoAIController.h"
#include "AI/Boss/Octo/PDOctoAttackComponent.h"
#include "AI/Boss/Octo/PDOctoConfigData.h"
#include "AI/Boss/Octo/PDOctoStateTreeTasks.h"
#include "AI/Boss/PDBossArena.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDOctoChargeTest, "PADO.AI.Octo.Charge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDOctoChargeTests
{
	float GetHealth(const ATPSCharacterBase& Player)
	{
		const UPDAbilitySystemComponent* ASC = PDOctoTestUtils::GetPlayerASC(Player);
		return ASC ? ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()) : -1.0f;
	}

	UPDOctoConfigData* MakeConfig()
	{
		UPDOctoConfigData* Config = NewObject<UPDOctoConfigData>(GetTransientPackage());
		Config->MeleeStartRange = 200.0f;
		Config->MeleeComboWindupSeconds = 0.4f;
		Config->MeleeComboLockSeconds = 0.2f;
		Config->MeleeComboAngleDegrees = 120.0f;
		Config->ChargeMinRange = 500.0f;
		Config->ChargeMaxRange = 2000.0f;
		Config->ChargeWindupSeconds = 1.0f;
		Config->ChargeLockSeconds = 0.6f;
		Config->ChargeDistance = 1000.0f;
		Config->ChargeSpeed = 1400.0f;
		Config->ChargeSpinUpSeconds = 0.5f;
		Config->ChargeEffect.Damage = 30.0f;
		Config->ChargeArrivedRecoverySeconds = 0.3f;
		Config->ChargeWallRecoverySeconds = 3.0f;
		Config->ChargeHaltedRecoverySeconds = 1.0f;
		Config->ChargeCooldownSeconds = 8.0f;
		return Config;
	}
}

/**
 * 옥토 돌진: 시작 거리 구간, 전조·고정 → 구르기(차단 해제·이동 속도), 지나간 구간 피해(돌진당 1회·옆 대상 제외),
 * 정상 종료 → 짧은 회복 → 연계 대상 예약 → 연계 근접(짧은 전조), 벽 충돌 → 긴 회복·연계 없음, 아레나 경계 → 일반 회복, 정리.
 * 대역: 서버 타이머·이동 Tick 대신 단계 함수를 부르고 옥토 위치를 직접 옮긴 뒤 이동 갱신을 부른다. 벽 충돌은 막힘 알림을 직접 준다.
 * 범위 밖: 시험 월드에 바닥·NavMesh가 없어 시작 조건의 경로 검사(CanStartCharge 성공)와 실제 걷기 이동, 겹침 해소 뒤 복원 시점,
 * 동작 재생·복제, StateTree 실행은 확인하지 않는다.
 */
bool FPDOctoChargeTest::RunTest(const FString& Parameters)
{
	using namespace PDOctoChargeTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Octo world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDOcto* Octo = nullptr;
	APDOctoAIController* AI = PDOctoTestUtils::SpawnOcto(*World, Octo);
	APDBossArena* Arena = World->SpawnActor<APDBossArena>(Spawn);
	// 옥토는 원점에서 +X를 본다. 구역은 가로·세로 ±1250.
	ATPSCharacterBase* Target = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(900, 0, 0));
	ATPSCharacterBase* OnPath = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(400, 0, 0));
	ATPSCharacterBase* Side = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(400, 400, 0));
	UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	if (!AI || !Octo || !Arena || !Target || !OnPath || !Side || !Attack || !PDOctoTestUtils::GetPlayerASC(*OnPath))
	{
		AddError(TEXT("Octo charge test actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Arena->SetActorScale3D(FVector(0.25f, 0.25f, 1.0f));
	Octo->Arena = Arena;
	Octo->Config = MakeConfig();
	Octo->DispatchBeginPlay();
	FTimerManager& Timers = World->GetTimerManager();
	UCharacterMovementComponent* Movement = Octo->GetCharacterMovement();
	const float BaseWalkSpeed = Movement->MaxWalkSpeed;
	UCapsuleComponent* Capsule = Octo->GetCapsuleComponent();
	const ECollisionResponse BasePawnResponse = Capsule->GetCollisionResponseToChannel(ECC_Pawn);

	// 시작 거리 구간: 근접 거리 안(구간 아래)은 돌진하지 않는다.
	TestFalse(TEXT("No charge inside the minimum range"), Attack->CanStartCharge(OnPath));

	// 전조·고정 → 구르기.
	AI->SetCurrentTarget(Target);
	Attack->BeginAttack(EPDOctoAttackType::Charge, Target, 1.0f, 0.6f);
	TestTrue(TEXT("Charge windup"), Attack->GetAttackState().Type == EPDOctoAttackType::Charge
		&& Attack->GetAttackState().Phase == EPDOctoAttackPhase::Windup);
	TestEqual(TEXT("Charge windup timer"), Timers.GetTimerRemaining(Attack->PhaseTimer), 1.0f, 0.01f);
	TestEqual(TEXT("Charge lock timer"), Timers.GetTimerRemaining(Attack->LockTimer), 0.6f, 0.01f);
	Attack->LockTarget();
	TestTrue(TEXT("Locked toward the target"), Attack->GetAttackState().LockedDirection.Equals(FVector::ForwardVector, 0.01f));
	Attack->AdvancePhase();
	// 전조 뒤 제자리 회전 가속: 이동·차단 해제 없음.
	TestTrue(TEXT("Spinning up in place"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Execute
		&& Attack->GetAttackState().Step == 0 && !Attack->bCharging);
	TestEqual(TEXT("Spin-up time"), Timers.GetTimerRemaining(Attack->PhaseTimer), 0.5f, 0.01f);
	TestEqual(TEXT("No charge speed while spinning up"), Movement->MaxWalkSpeed, BaseWalkSpeed, 0.01f);
	TestFalse(TEXT("Players still blocked while spinning up"), Attack->bPawnOverlapGrace);
	Attack->AdvancePhase();
	TestTrue(TEXT("Rolling"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Execute && Attack->GetAttackState().Step == 1 && Attack->bCharging);
	TestEqual(TEXT("Charge speed"), Movement->MaxWalkSpeed, 1400.0f, 0.01f);
	TestTrue(TEXT("Players are not blocked while charging"), Attack->bPawnOverlapGrace
		&& Capsule->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Overlap);

	// 지나간 구간의 플레이어만 한 번 맞는다.
	const float OnPathStart = GetHealth(*OnPath);
	const float SideStart = GetHealth(*Side);
	Octo->SetActorLocation(FVector(600, 0, 0));
	Attack->UpdateCharge(0.1f);
	TestTrue(TEXT("The player on the path is hit"), GetHealth(*OnPath) < OnPathStart);
	TestEqual(TEXT("The side player is not hit"), GetHealth(*Side), SideStart, 0.01f);
	const float OnPathAfter = GetHealth(*OnPath);
	Octo->SetActorLocation(FVector(700, 0, 0));
	Attack->UpdateCharge(0.1f);
	TestEqual(TEXT("One hit per charge"), GetHealth(*OnPath), OnPathAfter, 0.01f);
	TestTrue(TEXT("Still rolling before the end"), Attack->bCharging);

	// 정상 종료 → 짧은 회복 → 연계 예약(종료 지점 정면 근접 거리 안) → 연계 근접.
	Target->SetActorLocation(FVector(1100, 0, 0));
	Octo->SetActorRotation(FRotator::ZeroRotator);
	Octo->SetActorLocation(FVector(960, 0, 0));
	Attack->UpdateCharge(0.1f);
	TestTrue(TEXT("Arrived"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Recovery
		&& Attack->GetAttackState().ChargeEnd == EPDOctoChargeEnd::Arrived && !Attack->bCharging);
	TestEqual(TEXT("Arrived recovery"), Timers.GetTimerRemaining(Attack->PhaseTimer), 0.3f, 0.01f);
	TestEqual(TEXT("Walk speed restored"), Movement->MaxWalkSpeed, BaseWalkSpeed, 0.01f);
	Attack->AdvancePhase();
	TestTrue(TEXT("Charge task succeeds into the combo"), FPDOctoChargeTask::Step(*AI) == EStateTreeRunStatus::Succeeded);
	TestTrue(TEXT("The combo target is reserved"), Attack->GetPendingComboTarget() == Target);
	TestTrue(TEXT("Charge cooldown"), Attack->NextChargeTime > World->GetTimeSeconds());
	Attack->NextMeleeTime = 1000.0f;
	TestTrue(TEXT("Combo melee starts despite the melee cooldown"), FPDOctoMeleeTask::Begin(*AI));
	TestTrue(TEXT("Combo melee"), Attack->GetAttackState().Type == EPDOctoAttackType::Melee && Attack->GetAttackState().bCombo);
	TestEqual(TEXT("Short combo windup"), Timers.GetTimerRemaining(Attack->PhaseTimer), 0.4f, 0.01f);
	Octo->StopBossActions();
	TestNull(TEXT("No combo left after the stop"), Attack->GetPendingComboTarget());

	// 벽 충돌 → 긴 회복, 연계 없음.
	Octo->SetActorLocation(FVector::ZeroVector);
	Target->SetActorLocation(FVector(900, 0, 0));
	Attack->BeginAttack(EPDOctoAttackType::Charge, Target, 1.0f, 0.6f);
	Attack->AdvancePhase();
	Attack->AdvancePhase();
	FHitResult Wall;
	Wall.bBlockingHit = true;
	Wall.Location = FVector(200, 0, 0);
	Wall.ImpactPoint = FVector(234, 0, 0);
	Wall.Normal = Wall.ImpactNormal = FVector(-1, 0, 0);
	Octo->MoveBlockedBy(Wall);
	Octo->SetActorLocation(FVector(200, 0, 0));
	Attack->UpdateCharge(0.1f);
	TestTrue(TEXT("Wall end"), Attack->GetAttackState().ChargeEnd == EPDOctoChargeEnd::Wall);
	TestEqual(TEXT("Long wall recovery"), Timers.GetTimerRemaining(Attack->PhaseTimer), 3.0f, 0.01f);
	Attack->AdvancePhase();
	TestTrue(TEXT("No combo after a wall hit"), FPDOctoChargeTask::Step(*AI) == EStateTreeRunStatus::Failed);

	// 아레나 경계 → 일반 회복, 연계 없음.
	Octo->SetActorLocation(FVector(1200, 0, 0));
	Target->SetActorLocation(FVector(1230, 0, 0));
	Attack->BeginAttack(EPDOctoAttackType::Charge, Target, 1.0f, 0.6f);
	Attack->LockTarget();
	Attack->AdvancePhase();
	Attack->AdvancePhase();
	Attack->UpdateCharge(0.1f);
	TestTrue(TEXT("Boundary end"), Attack->GetAttackState().ChargeEnd == EPDOctoChargeEnd::Halted);
	TestEqual(TEXT("Normal recovery at the boundary"), Timers.GetTimerRemaining(Attack->PhaseTimer), 1.0f, 0.01f);
	Attack->AdvancePhase();
	TestTrue(TEXT("No combo after the boundary"), FPDOctoChargeTask::Step(*AI) == EStateTreeRunStatus::Failed);

	// 굴러가는 중 정리(사망·레이드 종료 경로): 이동 설정을 되돌린다.
	Octo->SetActorLocation(FVector::ZeroVector);
	Target->SetActorLocation(FVector(900, 0, 0));
	Attack->BeginAttack(EPDOctoAttackType::Charge, Target, 1.0f, 0.6f);
	Attack->AdvancePhase();
	Attack->AdvancePhase();
	Octo->StopBossActions();
	TestFalse(TEXT("Stopped charge ends"), Attack->IsAttacking() || Attack->bCharging);
	TestEqual(TEXT("Walk speed restored after the stop"), Movement->MaxWalkSpeed, BaseWalkSpeed, 0.01f);
	TestTrue(TEXT("Stopped charge is cancelled"), Attack->GetLastResult() == EPDOctoAttackResult::Cancelled);

	// 정상 종료 직전 감속: 감속 거리(1400 × 0.35 ÷ 2 = 245) 안에 들어오면 정지 동작(회복)으로 넘어가며 미끄러진다.
	{
		Octo->Config->ChargeBrakeSeconds = 0.35f;
		Octo->SetActorLocation(FVector::ZeroVector);
		Target->SetActorLocation(FVector(900, 0, 0));
		Attack->BeginAttack(EPDOctoAttackType::Charge, Target, 1.0f, 0.6f);
		Attack->AdvancePhase();
		Attack->AdvancePhase();
		Octo->SetActorLocation(FVector(700, 0, 0));
		Attack->UpdateCharge(0.1f);
		TestTrue(TEXT("Outside the brake distance it keeps rolling"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Execute && !Attack->bChargeBraking);
		Octo->SetActorLocation(FVector(800, 0, 0));
		Attack->UpdateCharge(0.1f);
		TestTrue(TEXT("Braking starts the arrived recovery"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Recovery
			&& Attack->GetAttackState().ChargeEnd == EPDOctoChargeEnd::Arrived && Attack->bCharging && Attack->bChargeBraking);
		// 시험 월드는 이동하지 않아 속도가 0이므로 감속 시간은 상한(감속 시간 × 2 = 0.7)이고, 회복은 그 뒤 0.3초다.
		TestEqual(TEXT("Recovery waits for the slide"), Timers.GetTimerRemaining(Attack->PhaseTimer), 1.0f, 0.01f);
		TestEqual(TEXT("Charge speed kept while sliding"), Movement->MaxWalkSpeed, 1400.0f, 0.01f);
		Octo->SetActorLocation(FVector(998, 0, 0));
		Attack->UpdateCharge(0.1f);
		TestTrue(TEXT("The slide stops at the end point"), !Attack->bCharging && !Attack->bChargeBraking
			&& Attack->GetAttackState().Phase == EPDOctoAttackPhase::Recovery);
		TestEqual(TEXT("Walk speed restored after the slide"), Movement->MaxWalkSpeed, BaseWalkSpeed, 0.01f);
		Attack->AdvancePhase();
		TestTrue(TEXT("Braked charge counts as arrived"), Attack->LastChargeEnd == EPDOctoChargeEnd::Arrived && !Attack->IsAttacking());
	}

	// 차단 해제 복원: 겹친 플레이어가 없고 지상이면 원래 Pawn 응답으로 돌아간다.
	Attack->EndPawnOverlapGrace();
	TestEqual(TEXT("Pawn response restored"), Capsule->GetCollisionResponseToChannel(ECC_Pawn), BasePawnResponse);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
