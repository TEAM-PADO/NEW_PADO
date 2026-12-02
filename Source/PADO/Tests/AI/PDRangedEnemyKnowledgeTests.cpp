#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "AI/Components/PDAIThreatMemoryComponent.h"
#include "AI/Noise/PDAIShotReconstruction.h"
#include "AI/Components/PDAIUtilityOption.h"
#include "AI/RangedEnemy/PDRangedBrainComponent.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "AI/RangedEnemy/PDRangedPositionQuery.h"
#include "AI/RangedEnemy/Tactics/PDRangedTactic_CheckOther.h"
#include "AI/RangedEnemy/Tactics/PDRangedTactic_Engage.h"
#include "AI/RangedEnemy/Tactics/PDRangedTactic_Evade.h"
#include "AI/RangedEnemy/Tactics/PDRangedTactic_TurnToShooter.h"
#include "AbilitySystemComponent.h"
#include "Components/BoxComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "Character/PDHealthComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAIThreatMemoryTest, "PADO.AI.ThreatMemory.Basics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyKnowledgeTest, "PADO.AI.RangedEnemy.EngageOnSight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyDownedTargetTest, "PADO.AI.RangedEnemy.DownedTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyAllyFireLineTest, "PADO.AI.RangedEnemy.AllyFireLine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyDamageAggroTest, "PADO.AI.RangedEnemy.DamageAggro",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyTurnToShooterTest, "PADO.AI.RangedEnemy.TurnToShooter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyTurnNewShotTest, "PADO.AI.RangedEnemy.TurnOnlyForNewShots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyShotPathTest, "PADO.AI.RangedEnemy.ShotPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyCheckOtherTest, "PADO.AI.RangedEnemy.CheckOther",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDRangedEnemyKnowledgeTests
{
	struct FRig
	{
		UWorld* World = nullptr;
		APDRangedEnemy* Enemy = nullptr;
		APDRangedEnemyController* AI = nullptr;
	};

	ATPSCharacterBase* SpawnPossessedPlayer(UWorld& World, const FActorSpawnParameters& Spawn, const FVector& Location)
	{
		ATPSCharacterBase* Player = PDCharacterTestUtils::SpawnPlayerCharacter(&World, Location);
		APlayerController* Controller = World.SpawnActor<APlayerController>(Spawn);
		if (!Player || !Controller) return nullptr;
		Controller->Possess(Player);
		// 시험 월드에는 바닥이 없다. 떨어지면 거리·각도가 바뀐다.
		Player->GetCharacterMovement()->GravityScale = 0.0f;
		Player->GetCharacterMovement()->DisableMovement();
		return Player;
	}

	/** 원점에서 +X를 보는 원거리 적. 컨트롤러 틱은 꺼서 시험이 직접 돌린다. */
	bool SpawnEnemy(UWorld& World, const FActorSpawnParameters& Spawn, FRig& Out)
	{
		Out.World = &World;
		Out.Enemy = World.SpawnActor<APDRangedEnemy>(FVector(0, 0, 100), FRotator::ZeroRotator, Spawn);
		Out.AI = World.SpawnActor<APDRangedEnemyController>(Spawn);
		if (!Out.Enemy || !Out.AI) return false;
		Out.AI->Possess(Out.Enemy);
		Out.AI->SetActorTickEnabled(false);
		Out.Enemy->GetCharacterMovement()->GravityScale = 0.0f;
		return true;
	}

	void Down(ATPSCharacterBase& Player)
	{
		UPDHealthComponent* Health = Player.GetHealthComponent();
		FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(), TEXT("bCanBeDowned"))->SetPropertyValue_InContainer(Health, true);
		FindFProperty<FFloatProperty>(UPDHealthComponent::StaticClass(), TEXT("MaxDownedHealth"))->SetPropertyValue_InContainer(Health, 60.0f);
		UAbilitySystemComponent* AbilitySystem = Player.GetAbilitySystemComponent();
		const FGameplayEffectSpecHandle Spec = AbilitySystem->MakeOutgoingSpec(UPDGE_Damage::StaticClass(), 1.0f, AbilitySystem->MakeEffectContext());
		Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage, 1000.0f);
		AbilitySystem->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	}

	/** 시간만 흐르게 한다(액터 틱 없음). */
	void PassTime(UWorld& World, const float Seconds)
	{
		++GFrameCounter;
		World.Tick(LEVELTICK_TimeOnly, Seconds);
	}

	/** 확정할 때까지 걸린 시험 단계 수. 못 찾으면 INDEX_NONE. */
	int32 StepsUntilSpotted(UWorld& World, UPDAIThreatMemoryComponent& Memory, const AActor& Target, const int32 MaxSteps)
	{
		for (int32 Step = 1; Step <= MaxSteps; ++Step)
		{
			PassTime(World, 0.1f);
			Memory.SenseUpdate(0.1f);
			const FPDAIThreatRecord* Record = Memory.Find(&Target);
			if (Record && Record->IsSpotted()) return Step;
		}
		return INDEX_NONE;
	}
}

/**
 * 기억의 기본 규칙: 보이자마자 확정하지 않고 멀수록 오래 걸린다, 놓치면 오차가 커진다,
 * 소리·피격·근접 탄은 오차가 있는 위치로 기억한다, 적대가 아니면 기억하지 않는다.
 * 한계: 지각 시스템의 Sight 쿼리는 시험 월드에서 돌지 않는다. 기억 컴포넌트가 직접 하는 시야각·거리·선 검사만 쓴다.
 */
bool FPDAIThreatMemoryTest::RunTest(const FString& Parameters)
{
	using namespace PDRangedEnemyKnowledgeTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Threat memory world"), World)) return false;
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FRig Rig;
	ATPSCharacterBase* Player = SpawnPossessedPlayer(*World, Spawn, FVector(2000, 0, 100));
	if (!SpawnEnemy(*World, Spawn, Rig) || !Player)
	{
		AddError(TEXT("Threat memory actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDAIThreatMemoryComponent* Memory = Rig.AI->GetThreatMemory();

	// 멀리 있는 표적은 한 번 보고 바로 확정하지 않는다.
	PassTime(*World, 0.1f);
	Memory->SenseUpdate(0.1f);
	const FPDAIThreatRecord* First = Memory->Find(Player);
	TestTrue(TEXT("A far target is not spotted on the first look"), !First || !First->IsSpotted());
	const int32 FarSteps = StepsUntilSpotted(*World, *Memory, *Player, 60);
	TestTrue(TEXT("A far target in plain view is spotted eventually"), FarSteps != INDEX_NONE);
	TestTrue(TEXT("Spotting a far target takes noticeable time"), FarSteps >= 3);

	// 가까운 표적은 더 빨리 알아본다.
	Memory->ForgetAll();
	Player->SetActorLocation(FVector(400, 0, 100));
	const int32 NearSteps = StepsUntilSpotted(*World, *Memory, *Player, 60);
	TestTrue(TEXT("A near target is spotted sooner than a far one"), NearSteps != INDEX_NONE && NearSteps < FarSteps);

	// 시야에서 사라지면 마지막 본 자리를 기억하고, 시간이 지날수록 오차가 커진다.
	Player->SetActorLocation(FVector(-1000, 0, 100));
	PassTime(*World, 0.1f);
	Memory->SenseUpdate(0.1f);
	const FPDAIThreatRecord* Lost = Memory->Find(Player);
	if (TestNotNull(TEXT("A lost target is still remembered"), Lost))
	{
		TestEqual(TEXT("A lost target is unseen"), Lost->State, EPDAIThreatState::Unseen);
		const float ErrorAtLoss = Memory->GetLocationError(*Lost);
		for (int32 Index = 0; Index < 20; ++Index) PassTime(*World, 0.1f);
		TestTrue(TEXT("The location error grows while unseen"), Memory->GetLocationError(*Lost) >= ErrorAtLoss + 300.0f);
		TestTrue(TEXT("The remembered location is where it was last seen"),
			Memory->GetLastSeenLocation(Player).Equals(FVector(400, 0, 100), 1.0f));
	}

	// 총성: 정확한 좌표가 아니라 거리에 비례한 오차 안의 한 곳으로 기억한다.
	Memory->ForgetAll();
	const FVector ShotOrigin(3000, 500, 150);
	Memory->ReportHeardNoise(Player, ShotOrigin, TEXT("Gunshot"));
	const FPDAIThreatRecord* Heard = Memory->Find(Player);
	if (TestNotNull(TEXT("A heard gunshot creates a record"), Heard))
	{
		const float Error = Memory->GetLocationError(*Heard);
		TestTrue(TEXT("Gunshot error scales with distance"), Error > 150.0f && Error < 400.0f);
		TestTrue(TEXT("The estimate is inside the error radius"),
			FVector::Dist2D(Memory->GetEstimatedLocation(*Heard), ShotOrigin) <= Error + 1.0f);
		TestEqual(TEXT("A heard threat is not spotted"), Heard->State, EPDAIThreatState::Unseen);
	}

	// 피격: 공격자를 기억하고 경계가 최대에 가깝다.
	Memory->ForgetAll();
	Memory->ReportDamage(Player, 12.0f);
	const FPDAIThreatRecord* Hit = Memory->Find(Player);
	if (TestNotNull(TEXT("Damage creates a record"), Hit))
	{
		TestTrue(TEXT("Damage time is recorded"), Hit->LastDamageTime >= 0.0 && Hit->RecentDamage > 0.0f);
		TestTrue(TEXT("Being hit makes the enemy alert"), Memory->GetAlertLevel() >= 0.9f);
	}

	// 근접 탄: 나를 스친 사격은 쏜 위협을 기억한다. 먼 곳을 지나간 사격은 총성으로만 듣는다.
	Memory->ForgetAll();
	Memory->ReceiveShot(*Player, FVector(2500, 2000, 150), FVector(2500, -2000, 150), 0.0f);
	const FPDAIThreatRecord* FarShot = Memory->Find(Player);
	TestTrue(TEXT("A distant shot is heard but not a near miss"), FarShot && FarShot->LastHostileActTime < 0.0);
	Memory->ForgetAll();
	Memory->ReceiveShot(*Player, FVector(2500, 150, 150), FVector(-2500, 100, 150), 0.0f);
	const FPDAIThreatRecord* NearShot = Memory->Find(Player);
	TestTrue(TEXT("A shot passing close is a near miss"), NearShot && NearShot->LastHostileActTime >= 0.0);

	// 적대가 아닌 액터의 피격·소리는 기억하지 않는다.
	ACharacter* Neutral = World->SpawnActor<ACharacter>(FVector(500, 0, 100), FRotator::ZeroRotator, Spawn);
	Memory->ForgetAll();
	Memory->ReportDamage(Neutral, 10.0f);
	Memory->ReportHeardNoise(Neutral, FVector(500, 0, 100), TEXT("Gunshot"));
	TestNull(TEXT("A non-hostile actor is not remembered"), Memory->Find(Neutral));

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/**
 * 판단: 아무것도 모를 때는 교전하지 않고, 보이는 표적을 확정하면 교전으로 바뀌며 사격 지시를 낸다.
 * 놓치면 교전을 끝내고 순찰로 바로 돌아가지 않는다.
 * 한계: NavMesh가 없어 이동은 실패한다. 무기를 들지 않아 실제 발사는 확인하지 않는다.
 */
bool FPDRangedEnemyKnowledgeTest::RunTest(const FString& Parameters)
{
	using namespace PDRangedEnemyKnowledgeTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Engage world"), World)) return false;
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FRig Rig;
	// 처음에는 등 뒤 멀리(시야 밖).
	ATPSCharacterBase* Player = SpawnPossessedPlayer(*World, Spawn, FVector(-2500, 0, 100));
	if (!SpawnEnemy(*World, Spawn, Rig) || !Player)
	{
		AddError(TEXT("Engage actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	APDRangedEnemyController* AI = Rig.AI;
	const auto Run = [&](const float Seconds)
	{
		for (float Elapsed = 0.0f; Elapsed < Seconds - KINDA_SMALL_NUMBER; Elapsed += 0.05f)
		{
			PassTime(*World, 0.05f);
			AI->Tick(0.05f);
		}
	};
	Run(0.5f);
	TestNull(TEXT("No target while the player is out of sight"), AI->GetCurrentTarget());
	TestFalse(TEXT("No engagement before seeing anyone"), AI->GetBrain()->GetActiveOption()
		&& AI->GetBrain()->GetActiveOption()->IsA<UPDRangedTactic_Engage>());

	// 정면 15m에 나타난다. 알아보는 데 시간이 걸리고, 확정하면 교전한다.
	Player->SetActorLocation(FVector(1500, 0, 100));
	Run(0.1f);
	TestNull(TEXT("The player is not targeted at the first glance"), AI->GetCurrentTarget());
	Run(2.0f);
	TestTrue(TEXT("The player is targeted after being spotted"), AI->GetCurrentTarget() == Player);
	TestTrue(TEXT("The enemy engages a spotted target"), AI->GetBrain()->GetActiveOption()
		&& AI->GetBrain()->GetActiveOption()->IsA<UPDRangedTactic_Engage>());
	TestEqual(TEXT("Engaging allows firing"), AI->GetFireOrder().Mode, EPDRangedFireMode::Engage);
	TestTrue(TEXT("The body is told about the target"), Rig.Enemy->GetAttackTarget() == Player);

	// 등 뒤로 사라지면 교전을 끝낸다. 위치를 기억하므로 순찰로 바로 돌아가지 않는다.
	Player->SetActorLocation(FVector(-1500, 0, 100));
	Run(1.0f);
	TestNull(TEXT("The target is dropped once out of sight"), AI->GetCurrentTarget());
	const UPDAIUtilityOption* After = AI->GetBrain()->GetActiveOption();
	TestTrue(TEXT("A lost target is not forgotten at once"), AI->GetSituation().bHasThreat);
	TestTrue(TEXT("The enemy does not keep engaging an unseen target"), !After || !After->IsA<UPDRangedTactic_Engage>());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/** 기절한 플레이어는 보이더라도 표적으로 고르지 않는다. 활동 가능한 플레이어가 있으면 그쪽을 고른다. */
bool FPDRangedEnemyDownedTargetTest::RunTest(const FString& Parameters)
{
	using namespace PDRangedEnemyKnowledgeTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Downed target world"), World)) return false;
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FRig Rig;
	ATPSCharacterBase* Downed = SpawnPossessedPlayer(*World, Spawn, FVector(600, 0, 100));
	ATPSCharacterBase* Active = SpawnPossessedPlayer(*World, Spawn, FVector(-2500, 0, 100));
	if (!SpawnEnemy(*World, Spawn, Rig) || !Downed || !Active)
	{
		AddError(TEXT("Downed target actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	APDRangedEnemyController* AI = Rig.AI;
	const auto Run = [&](const float Seconds)
	{
		for (float Elapsed = 0.0f; Elapsed < Seconds - KINDA_SMALL_NUMBER; Elapsed += 0.05f)
		{
			PassTime(*World, 0.05f);
			AI->Tick(0.05f);
		}
	};
	Down(*Downed);
	TestTrue(TEXT("The first player is downed"), Downed->GetHealthComponent()->IsDowned());
	Run(1.5f);
	const FPDAIThreatRecord* Record = AI->GetThreatMemory()->Find(Downed);
	TestTrue(TEXT("The downed player is seen (the check is not vacuous)"), Record && Record->IsSpotted());
	TestNull(TEXT("A downed player alone is not targeted"), AI->GetCurrentTarget());

	Active->SetActorLocation(FVector(1200, 200, 100));
	Run(2.0f);
	TestTrue(TEXT("An active player is targeted over a closer downed one"), AI->GetCurrentTarget() == Active);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

bool FPDRangedEnemyAllyFireLineTest::RunTest(const FString& Parameters)
{
	// 눈(0,0,150)에서 20m 앞(2000,0,150)을 쏜다. 허용 거리 = 90 + 거리(m) × 5.
	const FVector Eye(0.0f, 0.0f, 150.0f);
	const FVector Point(2000.0f, 0.0f, 150.0f);
	auto Near = [&](const FVector& Ally)
	{
		const TArray<FVector> Points = {Ally};
		return PDRangedPositionQuery::IsLineNearPoints(Eye, Point, Points, 90.0f, 5.0f, 300.0f);
	};
	// 10m 앞: 허용 140cm.
	TestTrue(TEXT("Ally on the line blocks"), Near(FVector(1000.0f, 0.0f, 100.0f)));
	TestTrue(TEXT("Ally 130cm aside at 10m blocks"), Near(FVector(1000.0f, 130.0f, 100.0f)));
	TestFalse(TEXT("Ally 160cm aside at 10m is clear"), Near(FVector(1000.0f, 160.0f, 100.0f)));
	// 쏘는 곳 너머 3m까지는 빗나간 총알을 본다.
	TestTrue(TEXT("Ally just past the point blocks"), Near(FVector(2200.0f, 50.0f, 100.0f)));
	TestFalse(TEXT("Ally far past the point is clear"), Near(FVector(2500.0f, 0.0f, 100.0f)));
	// 뒤와 눈 바로 옆은 보지 않는다.
	TestFalse(TEXT("Ally behind is clear"), Near(FVector(-300.0f, 0.0f, 100.0f)));
	TestFalse(TEXT("Ally at the shooter is clear"), Near(FVector(10.0f, 20.0f, 100.0f)));
	// 높이 차가 몸 높이를 넘으면(다른 층) 걸리지 않는다.
	TestFalse(TEXT("Ally on another floor is clear"), Near(FVector(1000.0f, 0.0f, 500.0f)));
	return true;
}

/**
 * 주 위협 고르기(어그로): 최근 받은 피해를 최대 체력 1%마다 +1(최대 +40) 더한다. 주 위협을 바꾼 뒤 2초 동안은 점수가 역전돼도
 * 바꾸지 않고, 지금 주 위협이 쓰러지면 바로 바꾼다. 주 위협이 아니면서 나를 쏜 보이지 않는 위협은 옆 위협으로 상황에 남는다.
 * 한계: 컨트롤러 틱 없이 기억 갱신과 상황 갱신만 직접 부른다(판단 후보는 보지 않는다).
 */
bool FPDRangedEnemyDamageAggroTest::RunTest(const FString& Parameters)
{
	using namespace PDRangedEnemyKnowledgeTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Aggro world"), World)) return false;
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FRig Rig;
	// 앞 30m(보이는 위협, 점수 100 - 30)와 등 뒤 8m(시야 밖).
	ATPSCharacterBase* Front = SpawnPossessedPlayer(*World, Spawn, FVector(3000, 0, 100));
	ATPSCharacterBase* Behind = SpawnPossessedPlayer(*World, Spawn, FVector(-800, 0, 100));
	if (!SpawnEnemy(*World, Spawn, Rig) || !Front || !Behind)
	{
		AddError(TEXT("Aggro actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	APDRangedEnemyController* AI = Rig.AI;
	UPDAIThreatMemoryComponent* Memory = AI->GetThreatMemory();
	const FPDRangedSituation& S = AI->GetSituation();
	if (!TestTrue(TEXT("The front player is spotted"), StepsUntilSpotted(*World, *Memory, *Front, 100) != INDEX_NONE))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	AI->RefreshSituation();
	const float MaxHealth = S.MaxHealth;
	if (!TestTrue(TEXT("The enemy's max health is known"), MaxHealth > 0.0f))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	TestTrue(TEXT("The spotted player is the main threat"), S.Threat == Front);
	TestFalse(TEXT("No side shooter before anyone shoots"), S.bHasSideShooter);

	// 등 뒤에서 조금 맞는다: 보이는 위협이 그대로 주 위협이고, 쏜 쪽은 옆 위협이다.
	AI->NotifyDamaged(Behind, MaxHealth * 0.02f);
	AI->RefreshSituation();
	TestTrue(TEXT("A light hit from behind does not take the main threat"), S.Threat == Front);
	TestTrue(TEXT("The unseen shooter is the side shooter"), S.bHasSideShooter && S.SideShooter == Behind);
	TestTrue(TEXT("The side shooter is outside the view cone"), S.bSideShooterOutOfView);
	TestTrue(TEXT("The side shooter's recent damage is known"), FMath::IsNearlyEqual(S.SideShooterRecentDamage, MaxHealth * 0.02f, 0.01f));
	TestTrue(TEXT("The side shooter attacked just now"), S.SinceSideShooterAttacked < 0.01f);
	TestTrue(TEXT("The side shooter's estimate is near the shooter"),
		FVector::Dist2D(S.SideShooterLocation, Behind->GetActorLocation()) <= S.SideShooterError + 1.0f);

	// 등 뒤에서 많이 맞는다: 피해 점수(최대 +40)로 쏜 쪽이 주 위협이 된다.
	AI->NotifyDamaged(Behind, MaxHealth * 0.6f);
	AI->RefreshSituation();
	TestTrue(TEXT("Heavy damage makes the shooter the main threat"), S.Threat == Behind);
	TestFalse(TEXT("The main threat is not also the side shooter"), S.bHasSideShooter && S.SideShooter == Behind);

	// 피해 기억이 줄고(시간은 두고 감쇠만 30초어치) 앞 위협이 쏘기 시작해 점수가 역전돼도, 바꾼 지 2초 안이면 유지한다.
	Memory->SenseUpdate(30.0f);
	AI->NotifyDamaged(Front, 0.0f);
	AI->RefreshSituation();
	TestTrue(TEXT("The main threat is held right after a switch"), S.Threat == Behind);
	// 월드 틱은 한 번에 흐르는 시간을 자른다. 나눠서 흘린다.
	for (int32 Index = 0; Index < 21; ++Index) PassTime(*World, 0.1f);
	AI->RefreshSituation();
	TestTrue(TEXT("After the hold the higher score wins"), S.Threat == Front);

	// 바꾼 직후라도 지금 주 위협이 쓰러지면 바로 바꾼다.
	Down(*Front);
	Memory->SenseUpdate(0.01f);
	AI->RefreshSituation();
	TestTrue(TEXT("A downed main threat is replaced at once"), S.Threat == Behind);

	// 지금 주 위협의 가산점: 보이는 동안은 그대로, 안 보이면 마지막으로 보거나 맞은 뒤 4초에 걸쳐 0이 된다.
	FPDAIThreatRecord Held;
	Held.State = EPDAIThreatState::Spotted;
	TestEqual(TEXT("A visible main threat keeps the full bonus"), AI->GetCurrentThreatBonus(Held, 100.0), 12.0f);
	Held.State = EPDAIThreatState::Unseen;
	Held.LastHostileActTime = 10.0;
	TestEqual(TEXT("A hidden main threat keeps the bonus at first"), AI->GetCurrentThreatBonus(Held, 10.0), 12.0f);
	TestTrue(TEXT("The bonus fades while hidden"), FMath::IsNearlyEqual(AI->GetCurrentThreatBonus(Held, 12.0), 6.0f, 0.01f));
	TestEqual(TEXT("The bonus is gone after four seconds"), AI->GetCurrentThreatBonus(Held, 14.5), 0.0f);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/**
 * 옆에서 쏜 위협 돌아보기.
 * - 점수 규칙: 엄폐에 있거나 개활지면 사선에서 벗어나기보다 상위 후보 폭 넘게 높아 바로 돌아본다. 그 밖에서는 사선에서 벗어나기와
 *   상위 후보 폭 안에 들어 무작위로 갈리고, 가깝고 많이 맞을수록 높다. 오래전에 쐈거나 이미 시야각 안이면 0이거나 낮다.
 * - 교전 중 등 뒤에서 맞으면(시험 월드는 NavMesh가 없어 숨을 곳이 없는 개활지) 사선에서 벗어나기도 후보에 오르지만 돌아보기를 고르고,
 *   반응 뒤 쏜 쪽 추정 위치를 겨눈다. 못 찾으면 끝내고, 같은 위협은 몇 초 동안 다시 돌아보지 않는다. 돌아보는 중에 보이면 끝낸다.
 * 한계: 시험 월드에서는 몸이 실제로 돌지 않는다(이동 컴포넌트가 틱하지 않는다). 돌기 제한 시간 뒤 확인 단계로 넘어가는 경로만 본다.
 */
bool FPDRangedEnemyTurnToShooterTest::RunTest(const FString& Parameters)
{
	using namespace PDRangedEnemyKnowledgeTests;
	// 점수 규칙(기본값 기준).
	const UPDRangedTactic_TurnToShooter* TurnDefaults = GetDefault<UPDRangedTactic_TurnToShooter>();
	const float EvadeScore = GetDefault<UPDRangedTactic_Evade>()->UnseenShooterScore;
	const float Tolerance = GetDefault<UPDRangedBrainComponent>()->TopChoiceTolerance;
	FPDRangedSituation Base;
	Base.Time = 100.0;
	Base.bHasThreat = true;
	Base.bThreatSpotted = true;
	Base.ThreatDistance = 1500.0f;
	Base.MaxHealth = 100.0f;
	Base.bHasSideShooter = true;
	const auto Scored = [&](const float Distance, const float Damage, const bool bInCover, const bool bOpenGround,
		const float SinceAttacked = 0.3f, const bool bOutOfView = true)
	{
		FPDRangedSituation S = Base;
		S.SideShooterDistance = Distance;
		S.SideShooterRecentDamage = Damage;
		S.bInCover = bInCover;
		S.SinceSideShooterAttacked = SinceAttacked;
		S.bSideShooterOutOfView = bOutOfView;
		return TurnDefaults->EvaluateScore(S, bOpenGround);
	};
	TestTrue(TEXT("Open ground: turns at once"), Scored(1500.0f, 5.0f, false, true) > EvadeScore + Tolerance);
	TestTrue(TEXT("In cover: turns at once"), Scored(1500.0f, 5.0f, true, false) > EvadeScore + Tolerance);
	const float NearHeavy = Scored(400.0f, 30.0f, false, false);
	const float FarLight = Scored(3500.0f, 1.0f, false, false);
	TestTrue(TEXT("Cover nearby: a near, heavy hitter still ties with taking cover"), FMath::Abs(NearHeavy - EvadeScore) <= Tolerance);
	TestTrue(TEXT("Cover nearby: a far, light hitter still ties with taking cover"), FMath::Abs(FarLight - EvadeScore) <= Tolerance);
	TestTrue(TEXT("A closer shooter scores higher"), Scored(800.0f, 5.0f, false, false) > Scored(2500.0f, 5.0f, false, false));
	TestTrue(TEXT("More damage scores higher"), Scored(1500.0f, 20.0f, false, false) > Scored(1500.0f, 2.0f, false, false));
	TestEqual(TEXT("Cover nearby: no turn for an old hit"), Scored(1500.0f, 5.0f, false, false, 3.0f), 0.0f);
	TestTrue(TEXT("Arrived at cover a few seconds later: turns"), Scored(1500.0f, 5.0f, true, false, 4.0f) > 0.0f);
	TestEqual(TEXT("No turn for a hit long ago"), Scored(1500.0f, 5.0f, true, false, 7.0f), 0.0f);
	TestTrue(TEXT("Already in the view cone: lower"), Scored(1500.0f, 5.0f, false, true, 0.3f, false) < Scored(1500.0f, 5.0f, false, true));
	FPDRangedSituation SeenAfter = Base;
	SeenAfter.SideShooterDistance = 1500.0f;
	SeenAfter.SinceSideShooterAttacked = 0.3f;
	SeenAfter.bSideShooterOutOfView = true;
	SeenAfter.bSideShooterSeenSinceAttack = true;
	TestEqual(TEXT("Seen since it shot: no turn"), TurnDefaults->EvaluateScore(SeenAfter, true), 0.0f);
	FPDRangedSituation NoSide = Base;
	NoSide.bHasSideShooter = false;
	TestEqual(TEXT("No side shooter: no turn"), TurnDefaults->EvaluateScore(NoSide, true), 0.0f);

	// 월드: 앞 15m와 교전 중 등 뒤 8m에서 맞는다.
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Turn world"), World)) return false;
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FRig Rig;
	ATPSCharacterBase* Front = SpawnPossessedPlayer(*World, Spawn, FVector(1500, 0, 100));
	ATPSCharacterBase* Behind = SpawnPossessedPlayer(*World, Spawn, FVector(-800, 200, 100));
	if (!SpawnEnemy(*World, Spawn, Rig) || !Front || !Behind)
	{
		AddError(TEXT("Turn actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	APDRangedEnemyController* AI = Rig.AI;
	UPDRangedBrainComponent* Brain = AI->GetBrain();
	UPDRangedTactic_TurnToShooter* Turn = Brain->FindOption<UPDRangedTactic_TurnToShooter>();
	UPDRangedTactic_Evade* Evade = Brain->FindOption<UPDRangedTactic_Evade>();
	if (!TestNotNull(TEXT("The brain has the turn option"), Turn) || !TestNotNull(TEXT("The brain has the evade option"), Evade))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	const auto Run = [&](const float Seconds)
	{
		for (float Elapsed = 0.0f; Elapsed < Seconds - KINDA_SMALL_NUMBER; Elapsed += 0.05f)
		{
			PassTime(*World, 0.05f);
			AI->Tick(0.05f);
		}
	};
	const auto IsTurning = [&]()
	{
		const UPDAIUtilityOption* Active = Brain->GetActiveOption();
		return Active && Active->IsA<UPDRangedTactic_TurnToShooter>();
	};
	Run(2.0f);
	TestTrue(TEXT("The front player is engaged"), AI->GetCurrentTarget() == Front);

	AI->NotifyDamaged(Behind, 5.0f);
	Run(0.05f);
	TestTrue(TEXT("Taking cover scores too: hit from an unseen side while the main threat is visible and close"),
		FMath::IsNearlyEqual(Evade->Score(*Brain), Evade->UnseenShooterScore));
	TestTrue(TEXT("In the open it turns to the shooter"), IsTurning());
	Run(0.5f);
	const FVector Eye = Rig.Enemy->GetActorLocation();
	const FVector ToFocus = (AI->GetFocalPoint() - Eye).GetSafeNormal2D();
	const FVector ToShooter = (Behind->GetActorLocation() - Eye).GetSafeNormal2D();
	TestTrue(TEXT("After reacting it faces the shooter's estimated location"), FVector::DotProduct(ToFocus, ToShooter) > 0.9f);

	// 몸이 돌지 않는 시험 월드라 보이지 않는다: 확인 시간이 지나면 끝낸다.
	Run(2.5f);
	TestFalse(TEXT("Not found: the turn ends"), IsTurning());
	TestEqual(TEXT("It ended because nothing was found"), Turn->GetDebugDetail(), FString(TEXT("not found")));

	// 같은 위협에게 또 맞아도 곧바로 다시 돌아보지 않는다.
	AI->NotifyDamaged(Behind, 5.0f);
	Run(0.05f);
	TestFalse(TEXT("The same shooter is not turned to again at once"), IsTurning());
	TestEqual(TEXT("The turn scores zero while waiting"), Turn->Score(*Brain), 0.0f);

	// 대기 중에 맞은 것은 대기가 끝나도 뒤늦게 돌아볼 이유가 되지 않는다.
	bool bLateTurn = false;
	for (int32 Step = 0; Step < 120; ++Step)
	{
		Run(0.05f);
		bLateTurn |= IsTurning();
	}
	TestFalse(TEXT("A shot taken during the wait does not cause a late turn"), bLateTurn);

	// 기다린 뒤 새로 맞으면 다시 돌아본다.
	AI->NotifyDamaged(Behind, 5.0f);
	Run(0.05f);
	TestTrue(TEXT("After the wait it turns again"), IsTurning());

	// 돌아보는 중에 보이면 끝내고 누구를 상대할지는 주 위협 점수에 맡긴다.
	Behind->SetActorLocation(FVector(500, 300, 100));
	Run(0.6f);
	const FPDAIThreatRecord* Seen = AI->GetThreatMemory()->Find(Behind);
	TestTrue(TEXT("The shooter is seen"), Seen && Seen->IsSpotted());
	TestFalse(TEXT("Seeing the shooter ends the turn"), IsTurning());
	TestEqual(TEXT("It ended because the shooter was found"), Turn->GetDebugDetail(), FString(TEXT("found")));

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/** 같은 위협을 돌아본 뒤에는, 대기가 끝나도 새로 쏜 경우에만 다시 돌아본다. */
bool FPDRangedEnemyTurnNewShotTest::RunTest(const FString& Parameters)
{
	using namespace PDRangedEnemyKnowledgeTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("New shot world"), World)) return false;
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FRig Rig;
	ATPSCharacterBase* Front = SpawnPossessedPlayer(*World, Spawn, FVector(1500, 0, 100));
	ATPSCharacterBase* Behind = SpawnPossessedPlayer(*World, Spawn, FVector(-800, 200, 100));
	if (!SpawnEnemy(*World, Spawn, Rig) || !Front || !Behind)
	{
		AddError(TEXT("New shot actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	APDRangedEnemyController* AI = Rig.AI;
	UPDRangedBrainComponent* Brain = AI->GetBrain();
	UPDRangedTactic_TurnToShooter* Turn = Brain->FindOption<UPDRangedTactic_TurnToShooter>();
	if (!TestNotNull(TEXT("The brain has the turn option"), Turn))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	// 대기를 거의 없애 '새로 쐈는지'만 남긴다.
	Turn->RepeatSeconds = FVector2D(0.1, 0.1);
	const auto Run = [&](const float Seconds)
	{
		for (float Elapsed = 0.0f; Elapsed < Seconds - KINDA_SMALL_NUMBER; Elapsed += 0.05f)
		{
			PassTime(*World, 0.05f);
			AI->Tick(0.05f);
		}
	};
	const auto IsTurning = [&]()
	{
		const UPDAIUtilityOption* Active = Brain->GetActiveOption();
		return Active && Active->IsA<UPDRangedTactic_TurnToShooter>();
	};
	Run(2.0f);
	AI->NotifyDamaged(Behind, 5.0f);
	Run(0.05f);
	TestTrue(TEXT("It turns to the first shot"), IsTurning());
	Run(3.2f);
	TestFalse(TEXT("Not found: the turn ends"), IsTurning());
	bool bTurnedAgain = false;
	for (int32 Step = 0; Step < 20; ++Step)
	{
		Run(0.05f);
		bTurnedAgain |= IsTurning();
	}
	TestTrue(TEXT("The shooter is still remembered (the check is not vacuous)"), AI->GetSituation().bHasSideShooter);
	TestFalse(TEXT("It does not turn again without a new shot"), bTurnedAgain);
	AI->NotifyDamaged(Behind, 5.0f);
	Run(0.05f);
	TestTrue(TEXT("A new shot makes it turn again"), IsTurning());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/**
 * 주 위협이 보이지 않고 조용하면 기억하는 다른 위협 쪽을 확인한다.
 * - 점수 규칙: 조용한 시간이 대기보다 짧거나, 주 위협이 보이거나, 총탄이 날아오거나, 다른 위협이 시야각 안이거나 흐리면 0이다. 조용할수록 높다.
 * - 월드: 등 뒤 양쪽에서 맞은 뒤 조용해지면 다른 위협 쪽으로 몸을 돌려 확인하고, 못 찾으면 끝낸다(몸은 시험 월드에서 실제로 돌지 않는다).
 */
bool FPDRangedEnemyCheckOtherTest::RunTest(const FString& Parameters)
{
	using namespace PDRangedEnemyKnowledgeTests;
	const UPDRangedTactic_CheckOther* Defaults = GetDefault<UPDRangedTactic_CheckOther>();
	FPDRangedSituation Base;
	Base.Time = 100.0;
	Base.bHasThreat = true;
	Base.bThreatSpotted = false;
	Base.ThreatState = EPDAIThreatState::Unseen;
	Base.bThreatEverSeen = true;
	Base.SinceThreatSeen = 4.0f;
	Base.SinceShotAt = 4.0f;
	Base.bHasOtherThreat = true;
	Base.OtherThreatConfidence = 0.8f;
	Base.bOtherThreatOutOfView = true;
	const float Delay = 2.0f;
	TestTrue(TEXT("Quiet long enough: checks the other threat"), Defaults->EvaluateScore(Base, Delay) > 0.0f);
	FPDRangedSituation S = Base;
	S.SinceThreatSeen = 1.0f;
	TestEqual(TEXT("Not quiet long enough: no check"), Defaults->EvaluateScore(S, Delay), 0.0f);
	S = Base;
	S.bThreatSpotted = true;
	TestEqual(TEXT("Main threat visible: no check"), Defaults->EvaluateScore(S, Delay), 0.0f);
	S = Base;
	S.SinceShotAt = 1.0f;
	TestEqual(TEXT("Under fire: no check"), Defaults->EvaluateScore(S, Delay), 0.0f);
	S = Base;
	S.bOtherThreatOutOfView = false;
	TestEqual(TEXT("Already in the view cone: no check"), Defaults->EvaluateScore(S, Delay), 0.0f);
	S = Base;
	S.OtherThreatConfidence = 0.1f;
	TestEqual(TEXT("Too uncertain: no check"), Defaults->EvaluateScore(S, Delay), 0.0f);
	S = Base;
	S.SinceThreatSeen = 8.0f;
	S.SinceShotAt = 8.0f;
	TestTrue(TEXT("The longer it is quiet the higher"), Defaults->EvaluateScore(S, Delay) > Defaults->EvaluateScore(Base, Delay) - KINDA_SMALL_NUMBER
		&& Defaults->EvaluateScore(S, Delay) > Defaults->MinScore);

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Check other world"), World)) return false;
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FRig Rig;
	ATPSCharacterBase* Left = SpawnPossessedPlayer(*World, Spawn, FVector(-800, 900, 100));
	ATPSCharacterBase* Right = SpawnPossessedPlayer(*World, Spawn, FVector(-800, -900, 100));
	if (!SpawnEnemy(*World, Spawn, Rig) || !Left || !Right)
	{
		AddError(TEXT("Check other actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	APDRangedEnemyController* AI = Rig.AI;
	UPDRangedBrainComponent* Brain = AI->GetBrain();
	UPDRangedTactic_CheckOther* Check = Brain->FindOption<UPDRangedTactic_CheckOther>();
	if (!TestNotNull(TEXT("The brain has the check option"), Check))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	AI->NotifyDamaged(Left, 60.0f);
	AI->NotifyDamaged(Right, 2.0f);
	TWeakObjectPtr<AActor> Other;
	bool bChecked = false;
	bool bFaced = false;
	bool bEnded = false;
	for (float Elapsed = 0.0f; Elapsed < 20.0f && !bEnded; Elapsed += 0.05f)
	{
		PassTime(*World, 0.05f);
		AI->Tick(0.05f);
		const bool bActive = Brain->GetActiveOption() == Check;
		if (bActive && !bChecked)
		{
			bChecked = true;
			Other = AI->GetSituation().OtherThreat;
		}
		if (bActive && Check->GetDebugDetail() == TEXT("looking") && Other.IsValid())
		{
			const FVector ToFocus = (AI->GetFocalPoint() - Rig.Enemy->GetActorLocation()).GetSafeNormal2D();
			const FVector ToOther = (Other->GetActorLocation() - Rig.Enemy->GetActorLocation()).GetSafeNormal2D();
			bFaced |= FVector::DotProduct(ToFocus, ToOther) > 0.9f;
		}
		bEnded = bChecked && !bActive;
	}
	TestTrue(TEXT("When it goes quiet it checks the other threat"), bChecked);
	TestTrue(TEXT("It faces the other threat's estimated location"), bFaced);
	TestTrue(TEXT("Not found: the check ends"), bEnded);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

/**
 * 맞히려고 쏠 때의 총알 경로: 쏘는 곳에서 겨눈 부위까지 벽이 있으면 막힌 것이고, 겨눈 부위 너머나 옆의 벽은 상관없다.
 * 눈높이에서는 열려 있어도 총구 높이에서 낮은 벽에 걸리면 막힌 것으로 본다.
 * 한계: 시험 월드의 적은 무기를 들지 않아 총구 소켓은 쓰이지 않는다(CanShotReach는 시점에서 본다).
 */
bool FPDRangedEnemyShotPathTest::RunTest(const FString& Parameters)
{
	using namespace PDRangedEnemyKnowledgeTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Shot path world"), World)) return false;
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FRig Rig;
	ATPSCharacterBase* Player = SpawnPossessedPlayer(*World, Spawn, FVector(1000, 0, 100));
	if (!SpawnEnemy(*World, Spawn, Rig) || !Player)
	{
		AddError(TEXT("Shot path actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	const auto MakeWall = [&](const FVector& Center, const FVector& HalfSize)
	{
		AActor* Wall = World->SpawnActor<AActor>(Spawn);
		UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
		Box->SetBoxExtent(HalfSize);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionObjectType(ECC_WorldStatic);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Wall->SetRootComponent(Box);
		Box->RegisterComponent();
		Wall->SetActorLocation(Center);
		return Wall;
	};
	const FVector Eye(0.0f, 0.0f, 170.0f);
	const FVector Muzzle(0.0f, 0.0f, 90.0f);
	const FVector Aim(1000.0f, 0.0f, 150.0f);
	TestTrue(TEXT("Open path reaches"), PDAIShotReconstruction::IsShotPathClear(*Rig.Enemy, *Player, Eye, Aim));

	AActor* Wall = MakeWall(FVector(500, 0, 150), FVector(10, 200, 200));
	TestFalse(TEXT("A wall in between blocks"), PDAIShotReconstruction::IsShotPathClear(*Rig.Enemy, *Player, Eye, Aim));
	TestFalse(TEXT("The held-weapon check sees the same wall"), PDAIShotReconstruction::CanShotReach(*Rig.Enemy, *Player, Aim));
	Wall->SetActorLocation(FVector(500, 800, 150));
	TestTrue(TEXT("A wall to the side does not block"), PDAIShotReconstruction::IsShotPathClear(*Rig.Enemy, *Player, Eye, Aim));
	Wall->SetActorLocation(FVector(1500, 0, 150));
	TestTrue(TEXT("A wall behind the target does not block"), PDAIShotReconstruction::IsShotPathClear(*Rig.Enemy, *Player, Eye, Aim));
	Wall->Destroy();

	// 낮은 벽(0~110cm)이 총구 앞에 있다: 눈은 그 위로 보지만 총구 높이의 탄은 벽에 걸린다.
	AActor* LowWall = MakeWall(FVector(60, 0, 55), FVector(10, 200, 55));
	TestTrue(TEXT("The eye line passes over a low wall"), PDAIShotReconstruction::IsShotPathClear(*Rig.Enemy, *Player, Eye, Aim));
	TestFalse(TEXT("The muzzle line is blocked by the low wall"), PDAIShotReconstruction::IsShotPathClear(*Rig.Enemy, *Player, Muzzle, Aim));
	LowWall->Destroy();

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
