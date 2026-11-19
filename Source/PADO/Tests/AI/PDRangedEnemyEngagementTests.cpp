#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "GameFramework/Character.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyEngagementTest, "PADO.AI.RangedEnemy.EngagementWarning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Combat 시선 진입/종료와 교전 경계만 검증한다. 실제 발사와 StateTree 전환은 PIE 확인이 필요하다.
bool FPDRangedEnemyEngagementTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Engagement world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDRangedEnemy* Enemy = World->SpawnActor<APDRangedEnemy>(Spawn);
	APDRangedEnemyController* AI = World->SpawnActor<APDRangedEnemyController>(Spawn);
	ACharacter* TargetA = World->SpawnActor<ACharacter>(Spawn);
	ACharacter* TargetB = World->SpawnActor<ACharacter>(Spawn);
	if (!Enemy || !AI || !TargetA || !TargetB)
	{
		AddError(TEXT("Engagement actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	AI->SetPawn(Enemy);
	TestFalse(TEXT("No warning is pending before Combat entry"), Enemy->ShouldFireWarningShot());
	AI->CurrentTarget = TargetA;
	AI->BeginCombatFocus();
	TestTrue(TEXT("First Combat entry permits a warning"), Enemy->ShouldFireWarningShot());
	// 새 표적을 발견해도 첫 경고 준비를 중복 초기화하지 않는다.
	AI->CurrentTarget = TargetB;
	AI->BeginCombatFocus();
	TestTrue(TEXT("Target replacement keeps the pending opening warning"), Enemy->ShouldFireWarningShot());
	Enemy->MarkWarningShotFired();
	AI->CurrentTarget = TargetA;
	AI->BeginCombatFocus();
	TestFalse(TEXT("A new target during Combat does not permit another warning"), Enemy->ShouldFireWarningShot());
	TestTrue(TEXT("The fired warning remains recorded"), Enemy->HasFiredWarningShot());

	// Combat 시선을 종료해 수색한 뒤 다른 플레이어를 재발견해도 같은 교전이다.
	AI->EndCombatFocus();
	Enemy->StopAttack();
	AI->CurrentTarget = TargetB;
	AI->BeginCombatFocus();
	TestFalse(TEXT("Rediscovery after search does not repeat the warning"), Enemy->ShouldFireWarningShot());
	AI->EndCombatFocus();
	Enemy->StopAttack();
	Enemy->EndEngagement(); // 순찰 태스크의 실제 교전 종료 호출.
	Enemy->EndEngagement();
	TestFalse(TEXT("Patrol has no pending warning"), Enemy->ShouldFireWarningShot());
	AI->CurrentTarget = TargetA;
	AI->BeginCombatFocus();
	TestTrue(TEXT("Combat entry after patrol permits a new warning"), Enemy->ShouldFireWarningShot());
	AI->EndCombatFocus();
	Enemy->EndEngagement();
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
