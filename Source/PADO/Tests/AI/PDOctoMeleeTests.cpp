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
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Character/PDHealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDOctoMeleeTest, "PADO.AI.Octo.Melee",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDOctoMeleeTests
{
	float GetHealth(const ATPSCharacterBase& Player)
	{
		const UPDAbilitySystemComponent* ASC = PDOctoTestUtils::GetPlayerASC(Player);
		return ASC ? ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()) : -1.0f;
	}

	const AActor* GetDeathInstigator(const ATPSCharacterBase& Player)
	{
		const UPDHealthComponent* Health = Player.GetHealthComponent();
		const FStructProperty* Property = FindFProperty<FStructProperty>(UPDHealthComponent::StaticClass(), TEXT("LifeState"));
		const FPDLifeStateStruct* LifeState = Health && Property ? Property->ContainerPtrToValuePtr<FPDLifeStateStruct>(Health) : nullptr;
		return LifeState ? LifeState->Instigator.Get() : nullptr;
	}

	/** 판정 시각 계산을 확인하기 쉬운 값으로 고정한 시험 설정. */
	UPDOctoConfigData* MakeConfig()
	{
		UPDOctoConfigData* Config = NewObject<UPDOctoConfigData>(GetTransientPackage());
		Config->MeleeStartRange = 200.0f;
		Config->MeleeHeightTolerance = 0.0f;
		Config->MeleeWindupSeconds = 1.0f;
		Config->MeleeLockSeconds = 0.6f;
		Config->MeleeSecondStrikeSeconds = 0.5f;
		Config->MeleeFinisherSeconds = 0.5f;
		Config->MeleeRecoverySeconds = 0.8f;
		Config->MeleeCooldownSeconds = 3.0f;
		Config->MeleeNormalStrike.Reach = 200.0f;
		Config->MeleeNormalStrike.AngleDegrees = 90.0f;
		Config->MeleeNormalStrike.Effect.Damage = 10.0f;
		// 마무리 원: 옥토(원점, 캡슐 반경 34) 앞 +X 134에 중심, 반경 150(+대상 캡슐 반경).
		Config->MeleeFinisherStrike.CenterDistance = 100.0f;
		Config->MeleeFinisherStrike.Radius = 150.0f;
		Config->MeleeFinisherStrike.Effect.Damage = 20.0f;
		Config->MeleeFinisherStrike.Effect.KnockbackHorizontalSpeed = 600.0f;
		Config->MeleeFinisherStrike.Effect.KnockbackVerticalSpeed = 200.0f;
		return Config;
	}
}

/**
 * 옥토 근접 공통 틀: 시작 조건 → 전조·고정 → 1타·2타·마무리 → 회복, 시작한 공격은 표적이 사라져도 끝까지(몸 방향 고정), 고정 후 방향 유지,
 * 타격별 피격 기록, 기절자 피해·넉백 제외, 마무리 넉백, 처치자 기록, 즉시 정리.
 * 대역: 서버 타이머 대신 단계 함수(고정·단계 진행)를 차례로 부른다. 타이머 예약 시간은 따로 확인한다.
 * 범위 밖: 실제 시간 경과·StateTree 실행·동작 재생·복제(참가자 화면)·몸 회전 Tick·벽 가림(시험 월드에 지형 없음).
 */
bool FPDOctoMeleeTest::RunTest(const FString& Parameters)
{
	using namespace PDOctoMeleeTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Octo world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDOcto* Octo = nullptr;
	APDOctoAIController* AI = PDOctoTestUtils::SpawnOcto(*World, Octo);
	APDBossArena* Arena = World->SpawnActor<APDBossArena>(Spawn);
	// 옥토는 원점에서 +X를 본다. 캡슐 반경 합(옥토·플레이어)을 넘는 거리가 표면 거리다.
	ATPSCharacterBase* Front = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(168, 0, 0));
	ATPSCharacterBase* Side = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(0, 168, 0));
	ATPSCharacterBase* Far = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(600, 0, 0));
	ATPSCharacterBase* Downed = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(150, 60, 0));
	UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	if (!AI || !Octo || !Arena || !Front || !Side || !Far || !Downed || !Attack
		|| !PDOctoTestUtils::GetPlayerASC(*Front) || !PDOctoTestUtils::GetPlayerASC(*Downed))
	{
		AddError(TEXT("Octo melee test actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Arena->SetActorScale3D(FVector(0.25f, 0.25f, 1.0f));
	Octo->Arena = Arena;
	Octo->Config = MakeConfig();
	Octo->DispatchBeginPlay();
	FTimerManager& Timers = World->GetTimerManager();

	// 기절 플레이어(정면 범위 안).
	{
		UPDHealthComponent* Health = Downed->GetHealthComponent();
		FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(), TEXT("bCanBeDowned"))->SetPropertyValue_InContainer(Health, true);
		FindFProperty<FFloatProperty>(UPDHealthComponent::StaticClass(), TEXT("MaxDownedHealth"))->SetPropertyValue_InContainer(Health, 60.0f);
		UPDAbilitySystemComponent* DownedASC = PDOctoTestUtils::GetPlayerASC(*Downed);
		UPDGE_Damage::ApplyDamage(*DownedASC, *DownedASC, 1000.0f, Downed);
		TestTrue(TEXT("The downed player is downed"), Health->IsDowned());
	}

	// 시간 계산.
	TestEqual(TEXT("1st strike at the end of the windup"), Attack->GetMeleeStrikeTime(0), 1.0f, 0.001f);
	TestEqual(TEXT("2nd strike"), Attack->GetMeleeStrikeTime(1), 1.5f, 0.001f);
	TestEqual(TEXT("Finisher"), Attack->GetMeleeStrikeTime(2), 2.0f, 0.001f);
	{
		FPDOctoMeleeAnim Anim;
		Anim.StrikeSeconds = 0.4f;
		float Start = -1.0f, Rate = -1.0f;
		UPDOctoAttackComponent::GetAnimTiming(Anim, 1.0f, Start, Rate);
		TestTrue(TEXT("A long segment slows the motion so the swing lands on the strike time"),
			FMath::IsNearlyZero(Start) && FMath::IsNearlyEqual(Rate, 0.4f));
		UPDOctoAttackComponent::GetAnimTiming(Anim, 0.25f, Start, Rate);
		TestTrue(TEXT("A short segment skips the start at normal speed"),
			FMath::IsNearlyEqual(Start, 0.15f) && FMath::IsNearlyEqual(Rate, 1.0f));
		// 연타의 다음 동작: 원래 속도로 늦게 시작해 휘두르는 순간이 구간 끝(0.6초)에 온다.
		float Delay = -1.0f;
		Anim.StrikeSeconds = 0.37f;
		UPDOctoAttackComponent::GetChainedAnimTiming(Anim, 0.6f, 0.0f, Delay, Start);
		TestTrue(TEXT("The next combo motion starts late"), FMath::IsNearlyEqual(Delay, 0.23f, 0.001f) && FMath::IsNearlyZero(Start));
		UPDOctoAttackComponent::GetChainedAnimTiming(Anim, 0.6f, 0.33f, Delay, Start);
		TestTrue(TEXT("A late client starts it at the matching position"), FMath::IsNearlyZero(Delay) && FMath::IsNearlyEqual(Start, 0.1f, 0.001f));
		UPDOctoAttackComponent::GetChainedAnimTiming(Anim, 0.2f, 0.0f, Delay, Start);
		TestTrue(TEXT("A short interval skips the start"), FMath::IsNearlyZero(Delay) && FMath::IsNearlyEqual(Start, 0.17f, 0.001f));
	}

	// 시작 조건: 시작 거리 밖은 안 되고, 안이면 된다. StateTree 조건도 같은 판단이다.
	TestFalse(TEXT("No melee on a far player"), Attack->CanStartMelee(Far));
	TestTrue(TEXT("Melee on a player inside the start range"), Attack->CanStartMelee(Front));
	AI->SetCurrentTarget(Front);
	TestTrue(TEXT("Can Melee condition"), FPDOctoCanMeleeCondition::Test(*AI));

	// 시작한 공격은 끝까지 한다: 고정 전에 표적이 구역을 벗어나도 취소하지 않고 몸이 보는 방향으로 고정한다.
	const bool bSavedYaw = Octo->bUseControllerRotationYaw;
	TestTrue(TEXT("Melee task starts"), FPDOctoMeleeTask::Begin(*AI));
	TestTrue(TEXT("Windup"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Windup && !Attack->GetAttackState().bLocked);
	TestFalse(TEXT("The attack turns the body, not the focus"), Octo->bUseControllerRotationYaw);
	TestEqual(TEXT("Windup timer"), Timers.GetTimerRemaining(Attack->PhaseTimer), 1.0f, 0.01f);
	TestEqual(TEXT("Lock timer"), Timers.GetTimerRemaining(Attack->LockTimer), 0.6f, 0.01f);
	TestTrue(TEXT("Task running"), FPDOctoMeleeTask::Step(*AI) == EStateTreeRunStatus::Running);
	Front->SetActorLocation(FVector(2000, 0, 0));
	Octo->SetActorRotation(FRotator(0.0f, 30.0f, 0.0f));
	Attack->LockTarget();
	TestTrue(TEXT("A lost target does not cancel the attack"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Windup);
	TestTrue(TEXT("Locked toward the body facing"), Attack->GetAttackState().bLocked
		&& Attack->GetAttackState().LockedDirection.Equals(FRotator(0.0f, 30.0f, 0.0f).Vector(), 0.01f));
	for (int32 Index = 0; Index < UPDOctoAttackComponent::MeleeStrikeCount + 1; ++Index) Attack->AdvancePhase();
	TestFalse(TEXT("The attack runs to the end"), Attack->IsAttacking());
	TestTrue(TEXT("Task succeeds"), FPDOctoMeleeTask::Step(*AI) == EStateTreeRunStatus::Succeeded);
	TestEqual(TEXT("Body rotation settings are restored"), Octo->bUseControllerRotationYaw, bSavedYaw);
	Octo->SetActorRotation(FRotator::ZeroRotator);
	Front->SetActorLocation(FVector(168, 0, 0));
	TestFalse(TEXT("Cooldown after the attack"), Attack->CanStartMelee(Front));
	Attack->NextMeleeTime = 0.0f;

	// 정상 연타: 고정 → 1타 → 2타 → 마무리 → 회복.
	const float HealthStart = GetHealth(*Front);
	AI->SetCurrentTarget(Front);
	TestTrue(TEXT("Melee starts again"), FPDOctoMeleeTask::Begin(*AI));
	Attack->LockTarget();
	TestTrue(TEXT("Locked toward the target"), Attack->GetAttackState().bLocked
		&& Attack->GetAttackState().LockedDirection.Equals(FVector::ForwardVector, 0.01f));
	// 고정 뒤 옆으로 피하면 맞지 않는다(현재 위치로 다시 조준하지 않는다).
	Front->SetActorLocation(FVector(0, -168, 0));
	Attack->AdvancePhase();
	TestEqual(TEXT("A dodged 1st strike does no damage"), GetHealth(*Front), HealthStart, 0.01f);
	TestTrue(TEXT("The downed player in range is hit"), Attack->StrikeHits.Contains(TObjectKey<AActor>(Downed)));
	TestFalse(TEXT("Side player outside the angle is not hit"), Attack->StrikeHits.Contains(TObjectKey<AActor>(Side)));
	TestFalse(TEXT("Far player is not hit"), Attack->StrikeHits.Contains(TObjectKey<AActor>(Far)));
	TestEqual(TEXT("The same strike does not hit a target twice"), Attack->ApplyMeleeStrike(0), 0);
	TestTrue(TEXT("2nd strike interval"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Execute && Attack->GetAttackState().Step == 1);
	TestEqual(TEXT("2nd strike timer"), Timers.GetTimerRemaining(Attack->PhaseTimer), 0.5f, 0.01f);

	Front->SetActorLocation(FVector(168, 0, 0));
	Attack->AdvancePhase();
	const float HealthAfterSecond = GetHealth(*Front);
	TestTrue(TEXT("The 2nd strike damages the player back in front"), HealthAfterSecond < HealthStart);
	TestTrue(TEXT("Finisher interval"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Execute && Attack->GetAttackState().Step == 2);
	const FVector DownedLaunchBefore = Downed->GetCharacterMovement()->PendingLaunchVelocity;

	Attack->AdvancePhase();
	TestTrue(TEXT("The finisher damages more than a normal strike"),
		HealthAfterSecond - GetHealth(*Front) > HealthStart - HealthAfterSecond);
	TestTrue(TEXT("The finisher knocks the player away from the impact center"), Front->GetCharacterMovement()->PendingLaunchVelocity.X > 0.0f);
	TestTrue(TEXT("The finisher circle is in front of Octo"),
		Attack->GetFinisherCenter().Equals(Octo->GetActorLocation()
			+ FVector(Octo->GetCapsuleComponent()->GetScaledCapsuleRadius() + 100.0f, 0.0f, 0.0f), 1.0f));
	TestFalse(TEXT("A side player outside the circle is not hit by the finisher"), Attack->StrikeHits.Contains(TObjectKey<AActor>(Side)));
	TestFalse(TEXT("A far player outside the circle is not hit by the finisher"), Attack->StrikeHits.Contains(TObjectKey<AActor>(Far)));
	TestTrue(TEXT("The downed player is not knocked back"),
		Downed->GetCharacterMovement()->PendingLaunchVelocity.Equals(DownedLaunchBefore));
	TestTrue(TEXT("Recovery after the finisher"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Recovery);
	TestEqual(TEXT("Recovery timer"), Timers.GetTimerRemaining(Attack->PhaseTimer), 0.8f, 0.01f);
	Attack->AdvancePhase();
	TestTrue(TEXT("Task succeeds after the recovery"), FPDOctoMeleeTask::Step(*AI) == EStateTreeRunStatus::Succeeded);
	TestFalse(TEXT("Cooldown after a completed attack"), Attack->CanStartMelee(Front));
	Attack->NextMeleeTime = 0.0f;

	// 처치자 기록과 고정 뒤 표적 사망: 공격은 계속되고, 정지(사망·레이드 종료 경로)는 즉시 정리한다.
	PDOctoTestUtils::GetPlayerASC(*Front)->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 5.0f);
	AI->SetCurrentTarget(Front);
	TestTrue(TEXT("Melee starts on a weak player"), FPDOctoMeleeTask::Begin(*AI));
	Attack->LockTarget();
	Attack->AdvancePhase();
	TestFalse(TEXT("The 1st strike takes the player out"), Front->GetHealthComponent()->IsAlive());
	TestTrue(TEXT("Octo is recorded as the instigator"), GetDeathInstigator(*Front) == Octo);
	TestTrue(TEXT("A locked attack continues after the target is gone"), Attack->GetAttackState().Phase == EPDOctoAttackPhase::Execute);
	Octo->StopBossActions();
	TestFalse(TEXT("Stopping boss actions ends the attack"), Attack->IsAttacking());
	TestFalse(TEXT("No phase timer left"), Timers.IsTimerActive(Attack->PhaseTimer));
	TestTrue(TEXT("Stopped attack is cancelled"), Attack->GetLastResult() == EPDOctoAttackResult::Cancelled);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
