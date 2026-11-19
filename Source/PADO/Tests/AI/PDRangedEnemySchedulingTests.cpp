#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/PDTestWorldUtils.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "AI/RangedEnemy/PDRangedCoverComponent.h"
#include "Perception/AIPerceptionTypes.h"
#include "Perception/AISense_Hearing.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemySchedulingTest, "PADO.AI.RangedEnemy.Scheduling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 실제 TimerManager로 재평가 병합을 확인한다. EQS 완료 후 후보 목록은 직접 넣는다.
// NavMesh가 없어 후보는 탈락하며, 실제 경로 비용·EQS·StateTree 연결은 이 시험의 범위가 아니다.
bool FPDRangedEnemySchedulingTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Scheduling world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Enemy = World->SpawnActor<APDRangedEnemy>(Spawn);
	auto* Ally = World->SpawnActor<APDRangedEnemy>(Spawn);
	auto* AI = World->SpawnActor<APDRangedEnemyController>(Spawn);
	AActor* Threat = World->SpawnActor<AActor>(Spawn);
	AActor* OtherThreat = World->SpawnActor<AActor>(Spawn);
	if (!Enemy || !Ally || !AI || !Threat || !OtherThreat) return false;
	AI->SetPawn(Enemy);
	UPDRangedCoverComponent* Cover = AI->GetCoverComponent();
	if (!TestNotNull(TEXT("Controller owns the cover component"), Cover)) return false;

	const FAIStimulus FriendlyNoise(*GetDefault<UAISense_Hearing>(), 1.0f,
		Ally->GetActorLocation(), Enemy->GetActorLocation());
	AI->OnTargetPerceptionUpdated(Ally, FriendlyNoise);
	TestEqual(TEXT("Friendly stimulus does not evaluate targets"), AI->TargetRefreshCountForTests, 0);
	TestFalse(TEXT("Friendly stimulus does not queue an evaluation"), AI->bTargetRefreshQueued);
	for (int32 Request = 0; Request < 20; ++Request) AI->RequestTargetRefresh();
	TestTrue(TEXT("Repeated requests share one pending refresh"), AI->bTargetRefreshQueued);
	TestEqual(TEXT("Target evaluation is deferred"), AI->TargetRefreshCountForTests, 0);
	PDTestWorldUtils::AdvanceTimers(*World, 0.05f);
	TestEqual(TEXT("Twenty requests perform one evaluation"), AI->TargetRefreshCountForTests, 1);
	TestFalse(TEXT("The queue is cleared after execution"), AI->bTargetRefreshQueued);
	AI->RequestTargetRefresh();
	AI->CancelPendingTargetRefresh();
	PDTestWorldUtils::AdvanceTimers(*World, 0.05f);
	TestEqual(TEXT("Canceled target refresh is not executed"), AI->TargetRefreshCountForTests, 1);

	// 한 번에 후보 하나만 평가하도록 하여 분할 진행과 취소를 확인한다.
	Cover->CandidatesPerFrame = 1;
	AI->CurrentTarget = Threat;
	auto Work = [&]()
	{
		FPDRangedCoverEvaluation Job;
		Job.Pawn = Enemy;
		Job.Target = AI->CurrentTarget;
		Job.Origin = Enemy->GetActorLocation();
		Job.HitRevision = AI->HitRevision;
		for (int32 Index = 0; Index < 5; ++Index)
			Job.Candidates.Add(Job.Origin + FVector(5000.0f + Index * 100.0f, 0, 0));
		return Job;
	};
	Cover->CoverSearchStatus = EPDAICoverSearchStatus::Searching;
	Cover->CombatEvaluation = Work();
	const uint32 OldGeneration = Cover->CombatEvaluationGeneration;
	Cover->ProcessEvaluation(false, OldGeneration);
	TestTrue(TEXT("The unfinished batch remains pending"), Cover->CombatEvaluation.IsSet());
	if (!Cover->CombatEvaluation) return false;
	TestEqual(TEXT("Only one candidate is evaluated per scheduled step"), Cover->CombatEvaluation->NextCandidate, 1);
	TestEqual(TEXT("Partial evaluation does not publish Ready"), AI->GetCoverSearchStatus(), EPDAICoverSearchStatus::Searching);
	AI->CurrentTarget = OtherThreat;
	Cover->ProcessEvaluation(false, OldGeneration);
	TestFalse(TEXT("Target replacement discards the old batch"), Cover->CombatEvaluation.IsSet());
	TestFalse(TEXT("Canceled batch leaves no reservation"), Cover->CombatReservation.IsSet());
	Cover->CombatEvaluation = Work();
	Cover->CoverSearchStatus = EPDAICoverSearchStatus::Searching;
	Cover->ProcessEvaluation(false, OldGeneration);
	TestEqual(TEXT("Late old-generation callback cannot process the new batch"), Cover->CombatEvaluation->NextCandidate, 0);
	Cover->ResetCombatCover();
	TestFalse(TEXT("Reset discards candidates and their timer"), Cover->CombatEvaluation.IsSet()
		|| World->GetTimerManager().IsTimerActive(Cover->CombatEvaluationTimer));
	// 실제 다음 틱 예약도 프레임마다 한 후보씩 진행하고 마지막에 실패 상태를 게시해야 한다.
	Cover->CoverSearchStatus = EPDAICoverSearchStatus::Searching;
	Cover->CombatEvaluation = Work();
	Cover->ProcessEvaluation(false, Cover->CombatEvaluationGeneration);
	++GFrameCounter;
	World->GetTimerManager().Tick(0.016f);
	TestTrue(TEXT("The next frame advances by one candidate"), Cover->CombatEvaluation.IsSet()
		&& Cover->CombatEvaluation->NextCandidate == 2);
	for (int32 Frame = 0; Frame < 4; ++Frame)
	{
		++GFrameCounter;
		World->GetTimerManager().Tick(0.016f);
	}
	TestFalse(TEXT("All rejected candidates finish the evaluation"), Cover->CombatEvaluation.IsSet());
	TestEqual(TEXT("A failed evaluation leaves Searching"), AI->GetCoverSearchStatus(), EPDAICoverSearchStatus::Failed);
	Cover->CoverSearchStatus = EPDAICoverSearchStatus::Searching;
	Cover->CombatEvaluation = Work();
	AI->SetPawn(Ally);
	Cover->ProcessEvaluation(false, Cover->CombatEvaluationGeneration);
	TestFalse(TEXT("A different pawn discards the old evaluation"), Cover->CombatEvaluation.IsSet());
	AI->SetPawn(Enemy);

	AI->CurrentTarget = nullptr;
	AI->bHasHitDirectionToInvestigate = true;
	AI->HitRevision = 12;
	Cover->HitCoverSearchStatus = EPDAICoverSearchStatus::Searching;
	Cover->HitEvaluation = Work();
	const uint32 HitGeneration = Cover->HitEvaluationGeneration;
	Cover->ProcessEvaluation(true, HitGeneration);
	TestTrue(TEXT("Hit cover also uses the shared budgeted evaluator"), Cover->HitEvaluation.IsSet()
		&& Cover->HitEvaluation->NextCandidate == 1);
	++AI->HitRevision;
	Cover->ProcessEvaluation(true, HitGeneration);
	TestFalse(TEXT("A new hit snapshot invalidates the previous evaluation"), Cover->HitEvaluation.IsSet());
	AI->RequestTargetRefresh();
	AI->OnUnPossess();
	TestFalse(TEXT("Unpossess clears pending target refresh"), AI->bTargetRefreshQueued);
	TestFalse(TEXT("Unpossess clears both cover batches"), Cover->CombatEvaluation.IsSet() || Cover->HitEvaluation.IsSet());
	return true;
}

#endif
