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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDOctoLeapTest, "PADO.AI.Octo.Leap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDOctoLeapTests
{
	float GetHealth(const ATPSCharacterBase& Player)
	{
		const UPDAbilitySystemComponent* ASC = PDOctoTestUtils::GetPlayerASC(Player);
		return ASC ? ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()) : -1.0f;
	}

	UPDOctoConfigData* MakeConfig()
	{
		UPDOctoConfigData* Config = NewObject<UPDOctoConfigData>(GetTransientPackage());
		Config->ChargeMinRange = 500.0f;
		Config->ChargeMaxRange = 2000.0f;
		Config->LeapMinRange = 2000.0f;
		Config->LeapMaxRange = 3500.0f;
		Config->LeapWindupSeconds = 1.2f;
		Config->LeapLockSeconds = 0.9f;
		Config->LeapFlightSeconds = 1.0f;
		Config->LeapArcHeight = 400.0f;
		// 체공 곡선 검사용(기본값은 멈춤 없는 일정 속도).
		Config->LeapHangStrength = 2.0f;
		Config->LeapApexTimeRatio = 0.55f;
		// 기존 흐름은 제자리에서 뛴다(도움닫기는 따로 검사).
		Config->LeapRunUpDistance = 0.0f;
		Config->LeapStrike.Radius = 300.0f;
		Config->LeapStrike.HeightTolerance = 100.0f;
		Config->LeapStrike.Effect.Damage = 40.0f;
		Config->LeapRecoverySeconds = 1.5f;
		Config->LeapFailedRecoverySeconds = 1.0f;
		Config->LeapCooldownSeconds = 10.0f;
		return Config;
	}
}

/**
 * 옥토 도약: 시작 거리·착지점 조건, 전조·고정(마지막 유효 착지점 유지, 착지점 쪽 방향) → 도움닫기(착지점 쪽 달리기 뒤 그 자리에서 이륙) → 비행(중력 없음·차단 해제·포물선 위치),
 * 착지 실패 → 피해 없는 낙하 → 실패 회복, 착지 범위 피해(원 안·같은 층만, 착지당 1회), 착지 성공 회복, 비행 중 정리.
 * 대역: 서버 타이머·이동 Tick 대신 단계 함수를 부르고, 시험 월드에 바닥·NavMesh가 없으므로 착지점은 직접 정한다.
 * 범위 밖: 착지점 검사 성공(바닥·NavMesh·포물선 경로)과 실제 착지 성공 판정, 바닥 도달 감지, 겹침 해소 뒤 복원 시점,
 * 동작 재생·복제, StateTree 실행은 확인하지 않는다(PIE로 확인).
 */
bool FPDOctoLeapTest::RunTest(const FString& Parameters)
{
	using namespace PDOctoLeapTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Octo world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDOcto* Octo = nullptr;
	APDOctoAIController* AI = PDOctoTestUtils::SpawnOcto(*World, Octo);
	APDBossArena* Arena = World->SpawnActor<APDBossArena>(Spawn);
	// 옥토는 원점에서 +X를 본다. 착지점은 (1000, 0) 부근.
	ATPSCharacterBase* Target = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(1000, 0, 0));
	ATPSCharacterBase* Inside = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(1000, 250, 0));
	ATPSCharacterBase* Outside = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(1000, 700, 0));
	ATPSCharacterBase* Upper = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(1000, -200, 400));
	UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	if (!AI || !Octo || !Arena || !Target || !Inside || !Outside || !Upper || !Attack || !PDOctoTestUtils::GetPlayerASC(*Inside))
	{
		AddError(TEXT("Octo leap test actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Octo->Arena = Arena;
	Octo->Config = MakeConfig();
	Octo->DispatchBeginPlay();
	FTimerManager& Timers = World->GetTimerManager();
	UCharacterMovementComponent* Movement = Octo->GetCharacterMovement();
	UCapsuleComponent* Capsule = Octo->GetCapsuleComponent();
	float PlayerRadius = 0.0f;
	float PlayerHalfHeight = 0.0f;
	Target->GetSimpleCollisionCylinder(PlayerRadius, PlayerHalfHeight);
	// 착지점 바닥 높이 = 같은 층 플레이어 발 높이.
	const FVector Goal(1000.0f, 0.0f, -PlayerHalfHeight);

	// 시작 조건: 도약 구간 밖(근접 거리)은 시작하지 않는다. 바닥·NavMesh가 없으면 착지점이 없어 시작하지 않는다.
	AI->SetCurrentTarget(Target);
	TestFalse(TEXT("No leap without a valid landing goal"), Attack->CanStartLeap(Target));

	// 전조·고정: 표적 발밑이 유효하지 않으면 마지막 유효 착지점을 유지한다(취소하지 않는다). 방향은 착지점 쪽.
	Attack->LeapGoal = Goal;
	Attack->BeginAttack(EPDOctoAttackType::Leap, Target, 1.2f, 0.9f);
	TestTrue(TEXT("Leap windup"), Attack->GetAttackState().Type == EPDOctoAttackType::Leap
		&& Attack->GetAttackState().Phase == EPDOctoAttackPhase::Windup);
	TestEqual(TEXT("Leap windup timer"), Timers.GetTimerRemaining(Attack->PhaseTimer), 1.2f, 0.01f);
	TestEqual(TEXT("Leap lock timer"), Timers.GetTimerRemaining(Attack->LockTimer), 0.9f, 0.01f);
	Target->SetActorLocation(FVector(0, 1000, 0));
	Attack->LockTarget();
	TestTrue(TEXT("The last valid goal is kept"), Attack->LeapGoal.Equals(Goal, 0.01f));
	TestTrue(TEXT("Locked toward the goal"), Attack->GetAttackState().LockedDirection.Equals(FVector::ForwardVector, 0.01f));

	// 비행: 중력 없음, 플레이어 차단 해제, 포물선 위치(중간에서 가장 높다).
	Attack->AdvancePhase();
	TestTrue(TEXT("Flying"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Execute
		&& Attack->GetAttackState().Step == UPDOctoAttackComponent::LeapFlightStep && Attack->bLeapFlying);
	TestTrue(TEXT("No gravity in flight"), Movement->MovementMode == MOVE_Flying);
	TestTrue(TEXT("Players are not blocked in flight"), Attack->bPawnOverlapGrace
		&& Capsule->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Overlap);
	const FVector Start = Attack->LeapStartCenter;
	Attack->UpdateLeapFlight(0.5f);
	const FVector OnArc = Attack->GetLeapArcPoint(Start, Goal, Attack->GetLeapFlightProgress(0.5f));
	TestTrue(TEXT("Half the flight time follows the timing curve"), Octo->GetActorLocation().Equals(OnArc, 1.0f));
	const FVector Mid = Attack->GetLeapArcPoint(Start, Goal, 0.5f);
	TestTrue(TEXT("The arc rises above the straight line"), Mid.Z > (Start.Z + Goal.Z + Capsule->GetScaledCapsuleHalfHeight()) * 0.5f + 300.0f);

	// 비행 시간 곡선: 빠르게 솟아(초반 속도 > 1) 꼭대기 시점에 경로 중간(멈칫, 속도 0), 빨라지며 내려찍어(끝 속도 > 1) 끝에 도착한다.
	const UPDOctoConfigData& LeapConfig = Octo->GetConfig();
	float Rate = 0.0f;
	TestEqual(TEXT("Flight starts at the start"), Attack->GetLeapFlightProgress(0.0f, &Rate), 0.0f, 0.001f);
	TestTrue(TEXT("Fast takeoff"), Rate > 1.0f);
	TestEqual(TEXT("Apex at the apex time"), Attack->GetLeapFlightProgress(LeapConfig.LeapApexTimeRatio, &Rate), 0.5f, 0.001f);
	TestEqual(TEXT("Hang at the apex"), Rate, 0.0f, 0.001f);
	TestEqual(TEXT("Flight ends at the goal"), Attack->GetLeapFlightProgress(1.0f, &Rate), 1.0f, 0.001f);
	TestTrue(TEXT("Fast slam"), Rate > 1.0f);
	// 체공 강도 1·꼭대기 0.5: 일정한 속도(멈춤 없는 포물선).
	UPDOctoConfigData& MutableLeapConfig = const_cast<UPDOctoConfigData&>(LeapConfig);
	MutableLeapConfig.LeapHangStrength = 1.0f;
	MutableLeapConfig.LeapApexTimeRatio = 0.5f;
	TestEqual(TEXT("Uniform flight progress"), Attack->GetLeapFlightProgress(0.25f, &Rate), 0.25f, 0.001f);
	TestEqual(TEXT("Uniform flight rate"), Rate, 1.0f, 0.001f);
	float ClipSeconds = -1.0f;
	float ClipRate = -1.0f;
	Attack->GetLeapFlightClipPlayback(0.25f, ClipSeconds, ClipRate);
	TestTrue(TEXT("No flight clips play at normal speed with flight time"),
		FMath::IsNearlyEqual(ClipSeconds, 0.25f, 0.001f) && FMath::IsNearlyEqual(ClipRate, 1.0f, 0.001f));
	MutableLeapConfig.LeapHangStrength = 2.0f;
	MutableLeapConfig.LeapApexTimeRatio = 0.55f;

	// 착지 실패(바닥 없음) → 피해 없이 낙하 → 실패 회복.
	const float InsideStart = GetHealth(*Inside);
	Attack->UpdateLeapFlight(0.5f);
	TestTrue(TEXT("Landing without a floor fails"), Attack->bLeapFalling && !Attack->bLeapFlying
		&& Attack->GetAttackState().Step == UPDOctoAttackComponent::LeapFallStep && Attack->GetAttackState().LeapEnd == EPDOctoLeapEnd::Failed);
	TestTrue(TEXT("Falling after the failure"), Movement->MovementMode == MOVE_Falling);
	TestEqual(TEXT("No damage on a failed landing"), GetHealth(*Inside), InsideStart, 0.01f);
	Attack->UpdateLeapFall(3.0f);
	TestTrue(TEXT("Failed recovery"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Recovery
		&& Attack->GetLastLeapEnd() == EPDOctoLeapEnd::Failed);
	TestEqual(TEXT("Failed recovery time"), Timers.GetTimerRemaining(Attack->PhaseTimer), 1.0f, 0.01f);
	Attack->AdvancePhase();
	TestTrue(TEXT("Leap task completes"), FPDOctoLeapTask::Step(*AI) == EStateTreeRunStatus::Succeeded);
	TestTrue(TEXT("Leap cooldown"), Attack->NextLeapTime > World->GetTimeSeconds());
	TestFalse(TEXT("No leap during the cooldown"), Attack->CanStartLeap(Target));

	// 착지 범위: 원 안·같은 층만, 착지당 1회. 가림 검사 시작점이 표적 캡슐 안에 들지 않게 착지점에서 조금 비켜 둔다.
	Target->SetActorLocation(FVector(900, 0, 0));
	Attack->LeapGoal = Goal;
	Attack->StrikeHits.Reset();
	const float TargetStart = GetHealth(*Target);
	const float OutsideStart = GetHealth(*Outside);
	const float UpperStart = GetHealth(*Upper);
	TestEqual(TEXT("Two players are inside the landing circle"), Attack->ApplyLeapDamage(), 2);
	TestTrue(TEXT("The player near the goal is hit"), GetHealth(*Target) < TargetStart);
	TestTrue(TEXT("The player inside the radius is hit"), GetHealth(*Inside) < InsideStart);
	TestEqual(TEXT("The player outside the radius is not hit"), GetHealth(*Outside), OutsideStart, 0.01f);
	TestEqual(TEXT("The player on another floor is not hit"), GetHealth(*Upper), UpperStart, 0.01f);
	TestEqual(TEXT("One hit per landing"), Attack->ApplyLeapDamage(), 0);

	// 착지 성공 회복 시간.
	Octo->SetActorLocation(FVector::ZeroVector);
	Attack->BeginAttack(EPDOctoAttackType::Leap, Target, 1.2f, 0.9f);
	Attack->BeginLeapRecovery(EPDOctoLeapEnd::Landed);
	TestTrue(TEXT("Landed recovery"), Attack->GetAttackState().LeapEnd == EPDOctoLeapEnd::Landed);
	TestEqual(TEXT("Landed recovery time"), Timers.GetTimerRemaining(Attack->PhaseTimer), 1.5f, 0.01f);
	Attack->AdvancePhase();
	TestTrue(TEXT("Landed leap completes"), Attack->GetLastResult() == EPDOctoAttackResult::Completed && !Attack->IsAttacking());

	// 도움닫기: 전조가 끝나면 착지점 쪽으로 달린 뒤(속도 변경·플레이어 차단 해제) 그 자리에서 뛰어오른다.
	{
		const float BaseWalkSpeed = Movement->MaxWalkSpeed;
		UPDOctoConfigData& RunUpConfig = const_cast<UPDOctoConfigData&>(Octo->GetConfig());
		RunUpConfig.LeapRunUpDistance = 300.0f;
		RunUpConfig.LeapRunUpSpeed = 1000.0f;
		Octo->SetActorLocation(FVector::ZeroVector);
		Attack->LeapGoal = Goal;
		Attack->BeginAttack(EPDOctoAttackType::Leap, Target, 1.2f, 0.9f);
		Attack->LockTarget();
		Attack->AdvancePhase();
		TestTrue(TEXT("Running up"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Execute
			&& Attack->GetAttackState().Step == UPDOctoAttackComponent::LeapRunUpStep && Attack->bLeapRunningUp && !Attack->bLeapFlying);
		TestEqual(TEXT("Run-up speed"), Movement->MaxWalkSpeed, 1000.0f, 0.01f);
		TestTrue(TEXT("Players are not blocked while running up"), Attack->bPawnOverlapGrace);
		Octo->SetActorLocation(FVector(100, 0, 0));
		Attack->UpdateLeapRunUp(0.1f);
		TestTrue(TEXT("Still running up before the distance"), Attack->bLeapRunningUp);
		Octo->SetActorLocation(FVector(295, 0, 0));
		Attack->UpdateLeapRunUp(0.1f);
		TestTrue(TEXT("Takes off after the run-up"), !Attack->bLeapRunningUp && Attack->bLeapFlying
			&& Attack->GetAttackState().Step == UPDOctoAttackComponent::LeapFlightStep);
		TestTrue(TEXT("The arc starts where the run-up ended"), Attack->LeapStartCenter.Equals(FVector(295, 0, 0), 1.0f));
		TestEqual(TEXT("Walk speed restored at takeoff"), Movement->MaxWalkSpeed, BaseWalkSpeed, 0.01f);
		Octo->StopBossActions();

		// 도움닫기 중 정리: 이동 설정을 되돌린다.
		Octo->SetActorLocation(FVector::ZeroVector);
		Attack->LeapGoal = Goal;
		Attack->BeginAttack(EPDOctoAttackType::Leap, Target, 1.2f, 0.9f);
		Attack->LockTarget();
		Attack->AdvancePhase();
		Octo->StopBossActions();
		TestFalse(TEXT("Stopped run-up ends"), Attack->IsAttacking() || Attack->bLeapRunningUp);
		TestEqual(TEXT("Walk speed restored after the stop"), Movement->MaxWalkSpeed, BaseWalkSpeed, 0.01f);
		RunUpConfig.LeapRunUpDistance = 0.0f;
	}

	// 비행 중 정리(레이드 종료 경로): 중력을 되돌리고 끝낸다.
	Octo->SetActorLocation(FVector::ZeroVector);
	Attack->LeapGoal = Goal;
	Attack->BeginAttack(EPDOctoAttackType::Leap, Target, 1.2f, 0.9f);
	Attack->AdvancePhase();
	Octo->StopBossActions();
	TestFalse(TEXT("Stopped leap ends"), Attack->IsAttacking() || Attack->bLeapFlying || Attack->bLeapFalling);
	TestTrue(TEXT("Gravity restored after the stop"), Movement->MovementMode == MOVE_Falling);
	TestTrue(TEXT("Stopped leap is cancelled"), Attack->GetLastResult() == EPDOctoAttackResult::Cancelled
		&& Attack->GetLastLeapEnd() == EPDOctoLeapEnd::None);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
