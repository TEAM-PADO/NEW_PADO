#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/AI/PDOctoTestUtils.h"
#include "AI/Boss/Octo/PDOcto.h"
#include "AI/Boss/Octo/PDOctoAIController.h"
#include "AI/Boss/Octo/PDOctoAttackComponent.h"
#include "AI/Boss/Octo/PDOctoConfigData.h"
#include "AI/Boss/Octo/PDOctoRock.h"
#include "AI/Boss/Octo/PDOctoZombieDropPoint.h"
#include "AI/Boss/PDBossArena.h"
#include "AI/Zombie/PDZombie.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "Character/PDHealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "TimerManager.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDOctoZombieDropTest, "PADO.AI.Octo.ZombieDrop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 옥토 천장 좀비 낙하: 인원별 수, 구역 안 지점만·플레이어 가까운 쪽 우선 고르기, 지점보다 많으면 지점 재사용,
 * 좀비 종류 미설정·지점 없음이면 낙하 없음, 예고(대기 목록·타이머), 동시 상한,
 * 보스 정지(예고 취소·떨어진 좀비 유지), 옥토 사망(예고 취소·떨어진 좀비 사망 처리),
 * 돌진 장애물 검사와 돌 비행 검사가 좀비를 통과(벽으로 보지 않음, 좀비에 꽂히지 않음).
 * 대역: 예고 뒤 실제 좀비 생성(래그돌 낙하)은 만들지 않고 대기 목록까지만 본다.
 * 범위 밖: 좀비 생성·낙하·착지·추격, 예고 FX 재생과 복제(PIE에서 확인).
 */
bool FPDOctoZombieDropTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Octo world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDOcto* Octo = nullptr;
	APDOctoAIController* AI = PDOctoTestUtils::SpawnOcto(*World, Octo);
	// 구역은 원점 중심 가로·세로 ±5000.
	APDBossArena* Arena = World->SpawnActor<APDBossArena>(Spawn);
	ATPSCharacterBase* Player = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(1500, 0, 0));
	UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	if (!AI || !Octo || !Arena || !Player || !Attack)
	{
		AddError(TEXT("Octo zombie drop test actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDOctoConfigData* Config = NewObject<UPDOctoConfigData>(GetTransientPackage());
	Config->ZombieDropCountByStartingPlayerCount = {4, 6, 8, 10};
	Config->ZombieDropAliveCap = 0;
	Config->ZombieDropWarningSeconds = 0.7f;
	Config->ZombieDropNearPointRatio = 0.5f;
	Octo->Arena = Arena;
	Octo->Config = Config;
	Octo->DispatchBeginPlay();
	FTimerManager& Timers = World->GetTimerManager();

	// 인원별 수: 레이드 초기화 전은 1인 칸, 2인이면 2번째 칸.
	TestEqual(TEXT("Drop count before the raid starts"), Attack->GetZombieDropCount(), 4);
	TestTrue(TEXT("Raid starts with two players"), Octo->InitializeForRaid(2));
	TestEqual(TEXT("Drop count for two players"), Attack->GetZombieDropCount(), 6);

	// 지점 없음: 아무것도 고르지 않는다.
	TArray<APDOctoZombieDropPoint*> Points;
	Attack->ChooseZombieDropPoints(2, Points);
	TestEqual(TEXT("No drop point, no choice"), Points.Num(), 0);

	// 플레이어(1500,0) 가까운 지점 둘, 먼 지점 둘, 구역 밖 지점 하나(천장 높이).
	auto SpawnPoint = [&](const FVector& Location)
	{
		return World->SpawnActor<APDOctoZombieDropPoint>(APDOctoZombieDropPoint::StaticClass(), Location, FRotator::ZeroRotator, Spawn);
	};
	APDOctoZombieDropPoint* NearA = SpawnPoint(FVector(1600, 0, 800));
	APDOctoZombieDropPoint* NearB = SpawnPoint(FVector(1400, 300, 800));
	APDOctoZombieDropPoint* FarA = SpawnPoint(FVector(-3000, 0, 800));
	APDOctoZombieDropPoint* FarB = SpawnPoint(FVector(-4000, -3000, 800));
	APDOctoZombieDropPoint* Outside = SpawnPoint(FVector(8000, 0, 800));
	if (!NearA || !NearB || !FarA || !FarB || !Outside)
	{
		AddError(TEXT("Drop points could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	// 가까운 쪽 절반(구역 안 4곳 중 2곳)만 후보: 두 마리면 가까운 두 지점 하나씩.
	for (int32 Try = 0; Try < 5; ++Try)
	{
		Attack->ChooseZombieDropPoints(2, Points);
		TestTrue(TEXT("Two near points"), Points.Num() == 2 && Points.Contains(NearA) && Points.Contains(NearB));
	}
	// 후보보다 많으면 그 다음 가까운 지점까지 넓힌다(먼 끝 지점은 아직 아님).
	Attack->ChooseZombieDropPoints(3, Points);
	TestTrue(TEXT("Third nearest joins"), Points.Num() == 3 && Points.Contains(NearA) && Points.Contains(NearB) && Points.Contains(FarA));
	// 구역 안 지점보다 많으면 모든 지점을 쓰고 다시 쓴다. 구역 밖 지점은 쓰지 않는다.
	Attack->ChooseZombieDropPoints(6, Points);
	TestEqual(TEXT("Six drops"), Points.Num(), 6);
	TestTrue(TEXT("All inside points used"), Points.Contains(NearA) && Points.Contains(NearB) && Points.Contains(FarA) && Points.Contains(FarB));
	TestFalse(TEXT("Outside point never used"), Points.Contains(Outside));

	// 좀비 종류 미설정: 낙하 없음.
	TestEqual(TEXT("No zombie class, no drop"), Attack->BeginZombieDrop(), 0);
	TestEqual(TEXT("Nothing pending"), Attack->GetActiveDroppedZombieCount(), 0);

	// 낙하: 인원별 수만큼 예고 대기, 예고 시간 뒤 생성 타이머.
	Config->ZombieDropClass = APDZombie::StaticClass();
	TestEqual(TEXT("Drop starts with six"), Attack->BeginZombieDrop(), 6);
	TestEqual(TEXT("Six pending"), Attack->GetActiveDroppedZombieCount(), 6);
	TestEqual(TEXT("Warning time"), Timers.GetTimerRemaining(Attack->ZombieDropTimer), 0.7f, 0.01f);

	// 동시 상한 8: 대기 6이면 두 마리만 더.
	Timers.ClearTimer(Attack->ZombieDropTimer);
	Config->ZombieDropAliveCap = 8;
	TestEqual(TEXT("Cap leaves room for two"), Attack->BeginZombieDrop(), 2);
	TestEqual(TEXT("Eight pending"), Attack->GetActiveDroppedZombieCount(), 8);
	Timers.ClearTimer(Attack->ZombieDropTimer);
	TestEqual(TEXT("Cap reached, no drop"), Attack->BeginZombieDrop(), 0);

	// 보스 정지(귀환 초기화·레이드 종료): 예고 중인 낙하만 취소하고, 떨어진 좀비는 그대로 둔다.
	auto SpawnDroppedZombie = [&](const FVector& Location)
	{
		const FTransform Transform(FRotator::ZeroRotator, Location);
		APDZombie* Zombie = World->SpawnActorDeferred<APDZombie>(APDZombie::StaticClass(), Transform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Zombie) return Zombie;
		Zombie->AutoPossessAI = EAutoPossessAI::Disabled;
		Zombie->FinishSpawning(Transform);
		Zombie->DispatchBeginPlay();
		return Zombie;
	};
	APDZombie* DroppedA = SpawnDroppedZombie(FVector(1600, 0, 100));
	APDZombie* DroppedB = SpawnDroppedZombie(FVector(1400, 300, 100));
	if (!DroppedA || !DroppedB || !DroppedA->IsAlive() || !DroppedB->IsAlive())
	{
		AddError(TEXT("Dropped zombies could not be spawned alive"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	// 낙하 좀비 체력 배율: 스폰 전에 정한 배율만큼 수치 에셋 최대 체력이 줄고, 배율 없는 좀비는 그대로다.
	TestEqual(TEXT("Drop health scale default"), GetDefault<UPDOctoConfigData>()->ZombieDropHealthScale, 0.6f);
	{
		const FTransform Transform(FRotator::ZeroRotator, FVector(1800, -300, 100));
		APDZombie* Scaled = World->SpawnActorDeferred<APDZombie>(APDZombie::StaticClass(), Transform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (TestNotNull(TEXT("Scaled zombie"), Scaled))
		{
			Scaled->AutoPossessAI = EAutoPossessAI::Disabled;
			Scaled->SetSpawnHealthScale(0.75f);
			Scaled->FinishSpawning(Transform);
			Scaled->DispatchBeginPlay();
			const UPDAbilitySystemComponent* BaseASC = DroppedA->GetPDAbilitySystemComponent();
			const UPDAbilitySystemComponent* ScaledASC = Scaled->GetPDAbilitySystemComponent();
			if (TestTrue(TEXT("Zombie ability systems"), BaseASC && ScaledASC))
			{
				const float BaseMax = static_cast<float>(BaseASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute()));
				TestTrue(TEXT("Unscaled zombie keeps stats max health"), BaseMax > 0.0f);
				TestEqual(TEXT("Scaled zombie max health"),
					static_cast<float>(ScaledASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute())), BaseMax * 0.75f, 0.01f);
				TestEqual(TEXT("Scaled zombie starts full"),
					static_cast<float>(ScaledASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute())), BaseMax * 0.75f, 0.01f);
			}
			Scaled->Destroy();
		}
	}
	// 돌진·돌은 좀비를 통과한다: 플레이어(1500,0)와 떨어진 줄 위에 좀비 하나를 세우고 그 줄을 검사한다.
	APDZombie* Blocker = SpawnDroppedZombie(FVector(0, -2000, 100));
	if (TestNotNull(TEXT("Blocker zombie"), Blocker))
	{
		const FVector LineStart(-600, -2000, 100);
		const FVector LineEnd(600, -2000, 100);
		ECollisionChannel Channel;
		FCollisionQueryParams Params;
		FCollisionResponseParams Responses;
		Attack->GetObstacleQuery(Channel, Params, Responses);
		FHitResult ChargeHit;
		TestFalse(TEXT("Charge path ignores the zombie"), World->SweepSingleByChannel(ChargeHit, LineStart, LineEnd, FQuat::Identity,
			Channel, Octo->GetCapsuleComponent()->GetCollisionShape(), Params, Responses));
		FHitResult ZombieImpact;
		ZombieImpact.bBlockingHit = true;
		ZombieImpact.HitObjectHandle = FActorInstanceHandle(Blocker);
		ZombieImpact.Location = FVector(-100, -2000, 100);
		ZombieImpact.ImpactPoint = FVector(-40, -2000, 100);
		ZombieImpact.Normal = ZombieImpact.ImpactNormal = FVector(-1, 0, 0);
		TestFalse(TEXT("A zombie is not a charge wall"), Attack->IsChargeWallHit(ZombieImpact));

		FActorSpawnParameters RockSpawn;
		RockSpawn.Owner = Octo;
		RockSpawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APDOctoRock* Rock = World->SpawnActor<APDOctoRock>(APDOctoRock::StaticClass(), LineStart, FRotator::ZeroRotator, RockSpawn);
		FHitResult RockHit;
		if (TestNotNull(TEXT("Rock"), Rock))
		{
			TestFalse(TEXT("Rock flight passes the zombie"), Rock->SweepFlight(LineStart, LineEnd, RockHit));
			Rock->Destroy();
		}
		Blocker->Destroy();
	}

	Attack->DroppedZombies = {DroppedA, DroppedB};
	// 상한을 풀고 한 번 더 예고(앞선 타이머는 꺼져 있어 바로 떨어뜨리지 않는다).
	Config->ZombieDropAliveCap = 0;
	TestEqual(TEXT("Another warning before the stop"), Attack->BeginZombieDrop(), 6);
	TestTrue(TEXT("Drop timer running before the stop"), Timers.IsTimerActive(Attack->ZombieDropTimer));
	Octo->StopBossActions();
	TestEqual(TEXT("Stop cancels the pending drops"), Attack->PendingZombieDrops.Num(), 0);
	TestFalse(TEXT("Stop clears the drop timer"), Timers.IsTimerActive(Attack->ZombieDropTimer));
	TestTrue(TEXT("Stop keeps the dropped zombies alive"), DroppedA->IsAlive() && DroppedB->IsAlive());
	TestEqual(TEXT("Dropped zombies still counted"), Attack->GetActiveDroppedZombieCount(), 2);

	// 옥토 사망: 살아 있는 낙하 좀비를 모두 사망 처리하고 목록을 비운다(이미 죽은 좀비는 건드리지 않음).
	DroppedB->GetHealthComponent()->Kill(nullptr, nullptr);
	TestEqual(TEXT("Warning before death"), Attack->BeginZombieDrop(), 6);
	TestTrue(TEXT("Octo dies"), Octo->GetHealthComponent()->Kill(nullptr, nullptr));
	Octo->StopBossActions();
	TestTrue(TEXT("Death kills the dropped zombie"), DroppedA->IsDead());
	TestEqual(TEXT("Death cancels the pending drops"), Attack->PendingZombieDrops.Num(), 0);
	TestFalse(TEXT("Death clears the drop timer"), Timers.IsTimerActive(Attack->ZombieDropTimer));
	TestEqual(TEXT("Death empties the dropped list"), Attack->DroppedZombies.Num(), 0);
	TestEqual(TEXT("No zombie drop after death"), Attack->BeginZombieDrop(), 0);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
