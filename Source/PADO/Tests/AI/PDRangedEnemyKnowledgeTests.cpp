#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "AI/Components/PDAIThreatMemoryComponent.h"
#include "AI/Components/PDAIUtilityOption.h"
#include "AI/RangedEnemy/PDRangedBrainComponent.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "AI/RangedEnemy/PDRangedPositionQuery.h"
#include "AI/RangedEnemy/Tactics/PDRangedTactic_Engage.h"
#include "AbilitySystemComponent.h"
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

#endif
