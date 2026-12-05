#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemySpawnManager.h"
#include "Tests/PDTestWorldUtils.h"

/** 보충 목표는 시작 인원별 값을 쓰고, 값이 없으면 기존 단일 값으로 돌아간다. 레이드 상태가 없는 월드는 1인 기준이다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemySpawnManagerPartyTargetsTest, "PADO.AI.RangedEnemy.SpawnManagerPartyTargets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDRangedEnemySpawnManagerPartyTargetsTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };

	APDRangedEnemySpawnManager* PerParty = World->SpawnActorDeferred<APDRangedEnemySpawnManager>(
		APDRangedEnemySpawnManager::StaticClass(), FTransform::Identity);
	PerParty->bSpawningEnabled = false;
	PerParty->TargetAliveCount = 20;
	PerParty->MaxReplacements = 30;
	PerParty->TargetAliveCountByPlayers = {10, 14, 18, 22};
	PerParty->MaxReplacementsByPlayers = {6, 10, 14, 18};
	PerParty->FinishSpawning(FTransform::Identity);
	PerParty->DispatchBeginPlay();
	TestEqual(TEXT("Solo target alive count"), PerParty->GetResolvedTargetAliveCount(), 10);
	TestEqual(TEXT("Solo replacement limit"), PerParty->GetResolvedMaxReplacements(), 6);

	APDRangedEnemySpawnManager* Single = World->SpawnActorDeferred<APDRangedEnemySpawnManager>(
		APDRangedEnemySpawnManager::StaticClass(), FTransform::Identity);
	Single->bSpawningEnabled = false;
	Single->TargetAliveCount = 20;
	Single->MaxReplacements = 30;
	Single->FinishSpawning(FTransform::Identity);
	Single->DispatchBeginPlay();
	TestEqual(TEXT("Empty party list keeps the single target"), Single->GetResolvedTargetAliveCount(), 20);
	TestEqual(TEXT("Empty party list keeps the single limit"), Single->GetResolvedMaxReplacements(), 30);
	return true;
}
#endif
