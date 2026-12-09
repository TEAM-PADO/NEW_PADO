#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/AI/PDOctoTestUtils.h"
#include "AI/Boss/Octo/PDOcto.h"
#include "AI/Boss/Octo/PDOctoAIController.h"
#include "AI/Boss/Octo/PDOctoAttackComponent.h"
#include "AI/Boss/Octo/PDOctoConfigData.h"
#include "AI/Boss/Octo/PDOctoRock.h"
#include "AI/Boss/Octo/PDOctoStateTreeTasks.h"
#include "AI/Boss/PDBossArena.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDOctoThrowTest, "PADO.AI.Octo.Throw",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDOctoThrowTests
{
	float GetHealth(const ATPSCharacterBase& Player)
	{
		const UPDAbilitySystemComponent* ASC = PDOctoTestUtils::GetPlayerASC(Player);
		return ASC ? ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()) : -1.0f;
	}

	UPDOctoConfigData* MakeConfig()
	{
		UPDOctoConfigData* Config = NewObject<UPDOctoConfigData>(GetTransientPackage());
		Config->ThrowMinRange = 800.0f;
		Config->ThrowMaxRange = 3500.0f;
		Config->RockCountByStartingPlayerCount = {2, 3, 4, 5};
		Config->ThrowSlamSeconds = 1.0f;
		Config->RockRiseSeconds = 0.5f;
		Config->RockGrabSeconds = 0.6f;
		Config->RockGrabAttachSeconds = 0.4f;
		Config->RockAimSeconds = 0.9f;
		Config->RockAimLockSeconds = 0.6f;
		Config->ThrowLeadRatio = 0.6f;
		Config->ThrowLeadMaxDistance = 400.0f;
		Config->RockFollowSeconds = 0.3f;
		Config->RockTauntSeconds = 1.5f;
		Config->ThrowRecoverySeconds = 1.0f;
		Config->ThrowCooldownSeconds = 10.0f;
		Config->RockImpact.Radius = 200.0f;
		Config->RockImpact.HeightTolerance = 100.0f;
		Config->RockImpact.Effect.Damage = 25.0f;
		Config->RockEmbedSeconds = 6.0f;
		return Config;
	}

	APDOctoRock* SpawnRock(UWorld& World, APDOcto& Octo, const FVector& Location)
	{
		FActorSpawnParameters Spawn;
		Spawn.Owner = &Octo;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return World.SpawnActor<APDOctoRock>(APDOctoRock::StaticClass(), Location, FRotator::ZeroRotator, Spawn);
	}
}

/**
 * 옥토 돌 투척: 인원별 돌 개수, 시작 조건, 돌을 하나도 놓지 못하면 바로 회복,
 * 돌마다 집기(돌 쪽 방향) → 조준(첫 돌은 현재 표적, 다음 돌은 보이는 다음 플레이어) → 고정 → 던짐(비행) → 던진 뒤 → 돌 사이 도발(마지막 돌 뒤 없음),
 * 꽂힌 지점 범위 피해(원 안·같은 층만, 돌마다 1회), 돌이 꽂히면 범위 피해, 정리(투척 중 이탈·보스 정지)에서 모든 돌 사라짐.
 * 대역: 서버 타이머 대신 단계 함수를 부르고, 시험 월드에 바닥이 없어 돌은 직접 만들어 넣는다.
 * 범위 밖: 고리 자리 검사 성공(바닥·NavMesh), 비행 중 충돌 검사와 시간 흐름, 손 소켓 부착 위치, 동작·FX·복제, StateTree 실행.
 */
bool FPDOctoThrowTest::RunTest(const FString& Parameters)
{
	using namespace PDOctoThrowTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Octo world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDOcto* Octo = nullptr;
	APDOctoAIController* AI = PDOctoTestUtils::SpawnOcto(*World, Octo);
	APDBossArena* Arena = World->SpawnActor<APDBossArena>(Spawn);
	// 옥토는 원점에서 +X를 본다.
	ATPSCharacterBase* First = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(1500, 0, 0));
	ATPSCharacterBase* Second = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(1500, 600, 0));
	UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	if (!AI || !Octo || !Arena || !First || !Second || !Attack || !PDOctoTestUtils::GetPlayerASC(*First))
	{
		AddError(TEXT("Octo throw test actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Octo->Arena = Arena;
	Octo->Config = MakeConfig();
	Octo->DispatchBeginPlay();
	FTimerManager& Timers = World->GetTimerManager();
	float PlayerRadius = 0.0f;
	float PlayerHalfHeight = 0.0f;
	First->GetSimpleCollisionCylinder(PlayerRadius, PlayerHalfHeight);

	// 인원별 개수: 레이드 초기화 전은 1인 칸, 3인이면 3번째 칸.
	TestEqual(TEXT("Rock count before the raid starts"), Attack->GetRockCount(), 2);
	if (Octo->InitializeForRaid(3)) TestEqual(TEXT("Rock count for three players"), Attack->GetRockCount(), 4);

	// 시작 조건: 바닥이 없어 지상이 아니면 시작하지 않는다.
	AI->SetCurrentTarget(First);
	TestFalse(TEXT("No throw while not on the ground"), Attack->CanStartThrow(First));

	// 돌을 하나도 놓지 못하면(바닥 없음) 내려찍은 뒤 바로 회복한다.
	Attack->BeginAttack(EPDOctoAttackType::Throw, First, 1.0f, 1.0f);
	TestEqual(TEXT("Slam windup"), Timers.GetTimerRemaining(Attack->PhaseTimer), 1.0f, 0.01f);
	Attack->AdvancePhase();
	TestTrue(TEXT("No rock spot means recovery"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Recovery);
	TestEqual(TEXT("Throw recovery"), Timers.GetTimerRemaining(Attack->PhaseTimer), 1.0f, 0.01f);
	Attack->AdvancePhase();
	TestTrue(TEXT("Throw task completes"), FPDOctoThrowTask::Step(*AI) == EStateTreeRunStatus::Succeeded);
	TestTrue(TEXT("Throw cooldown"), Attack->NextThrowTime > World->GetTimeSeconds());
	TestFalse(TEXT("No throw during the cooldown"), Attack->CanStartThrow(First));

	// 돌 두 개로 진행: 솟음 → 첫 돌 집기 → 조준(현재 표적) → 고정 → 던짐 → 두 번째 돌 조준(다음 플레이어).
	Attack->BeginAttack(EPDOctoAttackType::Throw, First, 1.0f, 1.0f);
	APDOctoRock* RockA = SpawnRock(*World, *Octo, FVector(0, 300, 0));
	APDOctoRock* RockB = SpawnRock(*World, *Octo, FVector(0, -300, 0));
	if (!TestNotNull(TEXT("Rock A"), RockA) || !TestNotNull(TEXT("Rock B"), RockB))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	RockA->BeginRising(RockA->GetActorLocation(), 0.5f);
	RockB->BeginRising(RockB->GetActorLocation(), 0.5f);
	Attack->ThrowRocks = {RockA, RockB};
	Attack->AllRocks = {RockA, RockB};
	TestTrue(TEXT("Rocks rise"), RockA->GetPhase() == EPDOctoRockPhase::Rising);

	Attack->AdvancePhase();
	TestTrue(TEXT("Rocks rising after the slam"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Execute
		&& Attack->GetAttackState().Step == 0);
	TestEqual(TEXT("Rise time"), Timers.GetTimerRemaining(Attack->PhaseTimer), 0.5f, 0.01f);
	Attack->AdvancePhase();
	TestEqual(TEXT("Grab the first rock"), static_cast<int32>(Attack->GetAttackState().Step), 1);
	TestTrue(TEXT("Facing the first rock"), Attack->GetAttackState().LockedDirection.Equals(FVector(0, 1, 0), 0.01f));
	TestEqual(TEXT("Grab time"), Timers.GetTimerRemaining(Attack->PhaseTimer), 0.6f, 0.01f);
	TestEqual(TEXT("The hand takes the rock during the grab"), Timers.GetTimerRemaining(Attack->LockTimer), 0.4f, 0.01f);
	// 집기도 상체가 돌 쪽(90도)으로 비틀고(한계 60), 한계를 넘는 만큼만 몸이 돈다.
	{
		Octo->SetActorRotation(FRotator::ZeroRotator);
		TestEqual(TEXT("Upper body twists toward the rock"), APDOcto::GetUpperBodyAimYaw(Octo), 60.0f, 0.5f);
		Attack->TickThrow(0.1f);
		const float GrabTurnStep = Octo->GetConfig().ThrowTurnRateDegrees * 0.1f;
		TestEqual(TEXT("The body turns only past the twist limit while grabbing"), static_cast<float>(Octo->GetActorRotation().Yaw),
			FMath::Min(30.0f, GrabTurnStep), 0.5f);
		Octo->SetActorRotation(FRotator::ZeroRotator);
	}
	Attack->AdvancePhase();
	TestTrue(TEXT("The first rock is held"), RockA->GetPhase() == EPDOctoRockPhase::Held);
	TestEqual(TEXT("Aim the first rock"), static_cast<int32>(Attack->GetAttackState().Step), 2);
	TestTrue(TEXT("The first rock aims at the current target"), Attack->AttackTarget.Get() == First);
	TestEqual(TEXT("Aim lock timer"), Timers.GetTimerRemaining(Attack->LockTimer), 0.6f, 0.01f);
	// 상체 비틀기: 조준 표적(복제) 쪽 Yaw 차이를 비틀기 한계(60)로 제한한다. 한계를 넘으면 그 안으로 들어올 만큼만 몸이 돈다.
	{
		TestTrue(TEXT("The aim target is replicated for the upper body"), Attack->ThrowAimTarget == First);
		Octo->SetActorRotation(FRotator(0.0f, 30.0f, 0.0f));
		TestEqual(TEXT("Upper body twists toward the target"), APDOcto::GetUpperBodyAimYaw(Octo), -30.0f, 0.5f);
		Attack->TickThrow(0.1f);
		TestEqual(TEXT("Inside the twist limit the body does not turn"), static_cast<float>(Octo->GetActorRotation().Yaw), 30.0f, 0.01f);
		Octo->SetActorRotation(FRotator(0.0f, 90.0f, 0.0f));
		TestEqual(TEXT("Twist is clamped to the limit"), APDOcto::GetUpperBodyAimYaw(Octo), -60.0f, 0.5f);
		Attack->TickThrow(0.1f);
		const float TurnStep = Octo->GetConfig().ThrowTurnRateDegrees * 0.1f;
		TestEqual(TEXT("Past the limit the body turns toward it"), static_cast<float>(Octo->GetActorRotation().Yaw),
			FMath::Max(60.0f, 90.0f - TurnStep), 0.5f);
		Octo->SetActorRotation(FRotator::ZeroRotator);
	}
	Attack->LockThrowTarget();
	TestTrue(TEXT("Aim locked at the target's feet"), Attack->bHasThrowGoal
		&& FVector::Dist2D(Attack->ThrowGoal, First->GetActorLocation()) < 1.0f);
	// 예측 조준: 수평 속도 × (고정 뒤 남은 조준 시간 + 비행 시간) × 반영 비율만큼 앞당기고, 최대 거리로 자른다. 멈춰 있으면 발밑.
	{
		UCharacterMovementComponent* Movement = First->GetCharacterMovement();
		const FVector Foot = Attack->ThrowGoal;
		const UPDOctoConfigData& LeadConfig = Octo->GetConfig();
		const float LeadSeconds = LeadConfig.RockAimSeconds - LeadConfig.RockAimLockSeconds
			+ APDOctoRock::ComputeFlightTime(Attack->GetThrowReleasePoint(), Foot + FVector(0.0f, 0.0f, LeadConfig.RockRadius),
				LeadConfig.RockArcHeight, LeadConfig.RockGravity);
		TestTrue(TEXT("A still target is aimed at its feet"), Attack->PredictThrowGoal(*First, Foot).Equals(Foot, 0.01f));
		Movement->Velocity = FVector(0.0f, 100.0f, 300.0f);
		const FVector Slow = Attack->PredictThrowGoal(*First, Foot);
		TestEqual(TEXT("Lead follows speed, time to impact and ratio"), static_cast<float>(Slow.Y - Foot.Y),
			100.0f * LeadSeconds * LeadConfig.ThrowLeadRatio, 0.5f);
		TestEqual(TEXT("Lead ignores vertical speed"), static_cast<float>(Slow.X), static_cast<float>(Foot.X), 0.01f);
		Movement->Velocity = FVector(0.0f, 5000.0f, 0.0f);
		TestEqual(TEXT("Lead is capped"), static_cast<float>(FVector::Dist2D(Attack->PredictThrowGoal(*First, Foot), Foot)),
			LeadConfig.ThrowLeadMaxDistance, 0.5f);
		Movement->Velocity = FVector::ZeroVector;
	}
	Attack->AdvancePhase();
	TestTrue(TEXT("The first rock flies"), RockA->GetPhase() == EPDOctoRockPhase::Flying);
	TestTrue(TEXT("The flying rock passes through its target"), RockA->FlightIgnored.Contains(TWeakObjectPtr<AActor>(First)));
	TestEqual(TEXT("Follow through"), static_cast<int32>(Attack->GetAttackState().Step), 3);
	// 다음 돌이 남아 있으면 도발(딜 타임) 뒤에 집는다.
	Attack->AdvancePhase();
	TestEqual(TEXT("Taunt between rocks"), static_cast<int32>(Attack->GetAttackState().Step),
		static_cast<int32>(UPDOctoAttackComponent::MakeThrowStep(0, UPDOctoAttackComponent::EThrowStage::Taunt)));
	TestEqual(TEXT("Taunt time"), Timers.GetTimerRemaining(Attack->PhaseTimer), 1.5f, 0.01f);
	Attack->AdvancePhase();
	TestEqual(TEXT("Grab the second rock"), static_cast<int32>(Attack->GetAttackState().Step),
		static_cast<int32>(UPDOctoAttackComponent::MakeThrowStep(1, UPDOctoAttackComponent::EThrowStage::Grab)));
	Attack->AdvancePhase();
	TestTrue(TEXT("The second rock aims at the next visible player"), Attack->AttackTarget.Get() == Second);
	TestTrue(TEXT("The controller follows the new target"), AI->GetCurrentTarget() == Second);
	// 마지막 돌을 던진 뒤에는 도발 없이 회복한다.
	Attack->LockThrowTarget();
	Attack->AdvancePhase();
	TestEqual(TEXT("Follow through the last rock"), static_cast<int32>(Attack->GetAttackState().Step),
		static_cast<int32>(UPDOctoAttackComponent::MakeThrowStep(1, UPDOctoAttackComponent::EThrowStage::Follow)));
	Attack->AdvancePhase();
	TestTrue(TEXT("No taunt after the last rock"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Recovery);

	// 투척 중 이탈: 모든 돌이 사라진다.
	Attack->CancelAttack();
	TestTrue(TEXT("Rocks are gone after the cancel"), RockA->IsGone() && RockB->IsGone());
	TestTrue(TEXT("Cancelled throw"), Attack->GetLastResult() == EPDOctoAttackResult::Cancelled);

	// 포물선: 고정 지점에 닿고, 꼭대기는 출발·도착 중 높은 쪽보다 꼭대기 높이만큼 위다.
	{
		const FVector Start(0, 0, 200);
		const FVector Goal(1500, 300, -50);
		const float Gravity = 1960.0f;
		const FVector Velocity = APDOctoRock::ComputeLaunchVelocity(Start, Goal, 300.0f, Gravity);
		const float FlightTime = FVector::Dist2D(Start, Goal) / Velocity.Size2D();
		TestTrue(TEXT("The arc reaches the goal"), APDOctoRock::GetArcPoint(Start, Velocity, Gravity, FlightTime).Equals(Goal, 1.0f));
		const float ApexTime = Velocity.Z / Gravity;
		TestEqual(TEXT("Arc apex height"), static_cast<float>(APDOctoRock::GetArcPoint(Start, Velocity, Gravity, ApexTime).Z), 500.0f, 1.0f);
	}

	// 꽂힌 지점 범위: 원 안·같은 층만, 돌마다 1회(다음 돌은 다시 맞는다).
	ATPSCharacterBase* Upper = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(1500, -150, 400));
	First->SetActorLocation(FVector(1400, 0, 0));
	Second->SetActorLocation(FVector(1500, 600, 0));
	APDOctoRock* Impact = SpawnRock(*World, *Octo, FVector(1500, 0, -PlayerHalfHeight));
	if (!TestNotNull(TEXT("Upper player"), Upper) || !TestNotNull(TEXT("Impact rock"), Impact))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	const FVector Center(1500, 0, -PlayerHalfHeight);
	const float FirstStart = GetHealth(*First);
	const float SecondStart = GetHealth(*Second);
	const float UpperStart = GetHealth(*Upper);
	TestEqual(TEXT("One player inside the impact circle"), Attack->HandleRockImpact(*Impact, Center), 1);
	TestTrue(TEXT("The player inside is hit"), GetHealth(*First) < FirstStart);
	TestEqual(TEXT("The player outside is not hit"), GetHealth(*Second), SecondStart, 0.01f);
	TestEqual(TEXT("The player on another floor is not hit"), GetHealth(*Upper), UpperStart, 0.01f);
	const float FirstAfter = GetHealth(*First);
	TestEqual(TEXT("Another rock hits again"), Attack->HandleRockImpact(*Impact, Center), 1);
	TestTrue(TEXT("Second rock damage"), GetHealth(*First) < FirstAfter);

	// 돌이 꽂히면 엄폐물로 남고 범위 피해를 준다.
	const float BeforeEmbed = GetHealth(*First);
	Impact->Embed(Center);
	TestTrue(TEXT("Embedded rock"), Impact->GetPhase() == EPDOctoRockPhase::Embedded);
	TestTrue(TEXT("Embedding damages the player nearby"), GetHealth(*First) < BeforeEmbed);
	TestTrue(TEXT("The hit player is replicated for the hit FX"), Impact->State.HitActors.Num() == 1 && Impact->State.HitActors[0].Get() == First);
	TestTrue(TEXT("Embedded rock lifetime"), Timers.GetTimerRemaining(Impact->PhaseTimer) > 5.9f);

	// 보스 정지(사망·레이드 종료·귀환 초기화): 끝난 투척의 꽂힌 돌도 사라진다.
	Attack->AllRocks = {Impact};
	Octo->StopBossActions();
	TestTrue(TEXT("Embedded rock is gone after the stop"), Impact->IsGone());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
