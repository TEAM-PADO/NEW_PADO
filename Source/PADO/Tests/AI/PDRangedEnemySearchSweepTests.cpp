#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/AI/PDSearchSweepTestDriver.h"
#include "AI/Components/PDAISearchSweepComponent.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemySearchSweepTest, "PADO.AI.RangedEnemy.SearchSweep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 원거리 적의 수색 단계 주변 이동(UPDAISearchSweepComponent)과 컨트롤러 정리 경로.
 * 한계: NavMesh가 없어 후보는 시험 대역이 넣고, 이동 요청 ID·진행 상태·정지·완료 알림도 대역(FPDSearchSweepTestDriver)이 흉내 낸다.
 * 실제 경로 이동·도착, 경로 추종 컴포넌트의 요청 교체·완료 알림 순서, 이동 방향 회전은 확인하지 못한다.
 * StateTree 태스크(Search Around Clue, 피격 수색 단계)와 그 수색 시간(Delay·HitSearchSeconds)은 에셋 문맥 없이 돌릴 수 없어
 * 컨트롤러 API만 확인한다.
 */
bool FPDRangedEnemySearchSweepTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Search sweep world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDRangedEnemy* Enemy = World->SpawnActor<APDRangedEnemy>(Spawn);
	APDRangedEnemy* OtherBody = World->SpawnActor<APDRangedEnemy>(Spawn);
	APDRangedEnemyController* AI = World->SpawnActor<APDRangedEnemyController>(Spawn);
	ACharacter* Threat = World->SpawnActor<ACharacter>(Spawn);
	if (!Enemy || !OtherBody || !AI || !Threat)
	{
		AddError(TEXT("Search sweep actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	AI->SetPawn(Enemy); // StateTree 에셋 없이 컨트롤러 API만 시험한다.
	Enemy->SetActorLocation(FVector(0, 0, 100));
	UCharacterMovementComponent* Movement = Enemy->GetCharacterMovement();
	const float BaseSpeed = 420.0f;
	Movement->MaxWalkSpeed = BaseSpeed * Enemy->GetMoveSpeedScale();
	UPDAISearchSweepComponent* Sweep = AI->GetSearchSweep();
	if (!TestNotNull(TEXT("Ranged controller owns the search sweep component"), Sweep))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	FPDSearchSweepTestDriver Driver;
	Driver.Install(*Sweep);
	const FPathFollowingResult Reached(EPathFollowingResult::Success, FPathFollowingResultFlags::None);
	const FPathFollowingResult Aborted(EPathFollowingResult::Aborted, FPathFollowingResultFlags::UserAbort);
	const auto Update = [AI](const float Seconds)
	{
		for (float Elapsed = 0.0f; Elapsed < Seconds - KINDA_SMALL_NUMBER; Elapsed += 0.1f) AI->UpdateSearchSweep(0.1f);
	};
	const auto Restored = [Enemy, BaseSpeed]() { return BaseSpeed * Enemy->GetMoveSpeedScale(); };

	// 시작: 중심 고정, 수색 속도(배율 한 번). 원거리 적은 높이 차 설정으로 같은 층을 판단한다.
	const FVector Center = Enemy->GetNavAgentLocation();
	AI->BeginSearchSweep(Center);
	TestTrue(TEXT("Search sweep starts after the clue approach"), Sweep->IsSearching());
	TestTrue(TEXT("Search center is the approach end position"), Sweep->GetCenter().Equals(Center));
	TestEqual(TEXT("Search speed applies the move speed scale once"), Movement->MaxWalkSpeed,
		Sweep->Speed * Enemy->GetMoveSpeedScale(), 0.01f);
	TestFalse(TEXT("Ranged enemy uses the height delta setting"), Sweep->bUseCapsuleHalfHeightAsMaxHeight);

	// 후보 규칙: 고정 중심 반경 안, 같은 층, 현재 위치·직전 목적지에서 충분히 떨어짐.
	const FVector Feet = Center;
	TestFalse(TEXT("Outside the fixed radius is rejected"), Driver.IsCandidateValid(Center + FVector(400, 0, 0), Feet));
	TestFalse(TEXT("Another floor is rejected"), Driver.IsCandidateValid(Center + FVector(200, 0, Sweep->MaxHeightDelta + 50.0f), Feet));
	TestFalse(TEXT("A point within the acceptance range of the current position is rejected"),
		Driver.IsCandidateValid(Center + FVector(60, 0, 0), Feet));
	TestTrue(TEXT("A distant point inside the radius is accepted"), Driver.IsCandidateValid(Center + FVector(250, 0, 0), Feet));
	Driver.SetPreviousGoal(Center + FVector(250, 0, 0));
	TestFalse(TEXT("The previous destination is not chosen again"), Driver.IsCandidateValid(Center + FVector(240, 40, 0), Feet));
	TestTrue(TEXT("A different direction is still available"), Driver.IsCandidateValid(Center + FVector(-250, 0, 0), Feet));
	Driver.SetPreviousGoal(NullOpt);
	// 반경이 작아 최소 간격이 75% 제한으로 줄어도 도착 허용 거리 안의 후보는 고르지 않는다.
	const float DefaultRadius = Sweep->Radius;
	const float Accept = Sweep->AcceptanceRadius;
	Sweep->Radius = Accept + 10.0f;
	TestFalse(TEXT("A small radius still rejects points inside the acceptance range"),
		Driver.IsCandidateValid(Center + FVector(Accept - 2.0f, 0, 0), Feet));
	TestTrue(TEXT("A small radius accepts points beyond the acceptance range"),
		Driver.IsCandidateValid(Center + FVector(Accept + 5.0f, 0, 0), Feet));
	Sweep->Radius = Accept;
	TestFalse(TEXT("A radius not larger than the acceptance range has no candidates"),
		Driver.IsCandidateValid(Center + FVector(Accept * 0.9f, 0, 0), Feet));
	Sweep->Radius = DefaultRadius;

	// 첫 선택: 너무 가까운 후보를 건너뛰고 유효 후보로 이동을 요청하며 요청 ID를 기록한다.
	Driver.Candidates = {Center + FVector(50, 0, 0), Center + FVector(0, 250, 0)};
	AI->UpdateSearchSweep(0.1f);
	TestEqual(TEXT("Candidate selection stops at the first valid point"), Driver.SourceCalls, 2);
	TestEqual(TEXT("One move is requested"), Driver.Requests.Num(), 1);
	const FAIRequestID FirstMove = Driver.MoveRequestID();
	TestTrue(TEXT("The request ID of the sweep move is tracked"), FirstMove.IsValid() && FirstMove == Driver.Active);

	// 진행 중인 자기 이동은 다시 요청하지 않는다.
	Update(1.0f);
	TestEqual(TEXT("No new query while the own move is active"), Driver.SourceCalls, 2);
	TestEqual(TEXT("No repeated request while the own move is active"), Driver.Requests.Num(), 1);

	// 늦게 온 이전 요청의 완료 알림은 현재 요청 상태를 바꾸지 않는다.
	Driver.Finish(FAIRequestID(42), Aborted);
	TestTrue(TEXT("A late completion of an old request is ignored"), Sweep->GetGoal().IsSet() && Driver.MoveRequestID() == FirstMove);

	// 도착하면 잠깐 멈춘 뒤 다음 지점을 고른다. 중심은 옮기지 않는다.
	Enemy->SetActorLocation(FVector(0, 250, 100));
	Driver.Finish(FirstMove, Reached);
	TestTrue(TEXT("Arrival is recorded"), Sweep->GetLastMoveEnd() == EPDAISearchSweepMoveEnd::Reached && !Sweep->GetGoal().IsSet());
	TestTrue(TEXT("The reached destination is remembered"),
		Driver.PreviousGoal().IsSet() && Driver.PreviousGoal()->Equals(Center + FVector(0, 250, 0)));
	Driver.Candidates = {Center + FVector(0, -250, 0)};
	Driver.SourceCalls = 0;
	AI->UpdateSearchSweep(Sweep->PauseSeconds * 0.5f);
	TestEqual(TEXT("No query during the pause after arrival"), Driver.SourceCalls, 0);
	AI->UpdateSearchSweep(Sweep->PauseSeconds * 0.5f + 0.01f);
	TestEqual(TEXT("The next point is requested after the pause"), Driver.Requests.Num(), 2);
	TestTrue(TEXT("The center stays at the approach end position"), Sweep->GetCenter().Equals(Center));

	// 다른 행동의 이동으로 교체되면 재시도 시간이 지나도 새 수색 이동을 요청하지 않고 그 이동을 멈추지 않는다.
	const FAIRequestID OtherMove(500);
	Driver.ReplaceWithOtherMove(OtherMove);
	TestTrue(TEXT("Replacement is recorded"), Sweep->GetLastMoveEnd() == EPDAISearchSweepMoveEnd::Replaced);
	const int32 CallsBeforeReplacedWait = Driver.SourceCalls;
	Update(Sweep->RetrySeconds + 0.5f);
	TestEqual(TEXT("No sweep request while another move is active"), Driver.Requests.Num(), 2);
	TestEqual(TEXT("No query while another move is active"), Driver.SourceCalls, CallsBeforeReplacedWait);
	TestEqual(TEXT("The other move is not stopped"), Driver.Stops, 0);
	TestTrue(TEXT("The other move remains active"), Driver.Active == OtherMove);

	// 종료해도 다른 행동의 이동은 멈추지 않고, 수색 전 속도로 되돌린다.
	AI->EndSearchSweep();
	TestFalse(TEXT("Ending the search stops the sweep"), Sweep->IsSearching());
	TestEqual(TEXT("Ending does not stop another move"), Driver.Stops, 0);
	TestTrue(TEXT("Ending keeps another move active"), Driver.Active == OtherMove);
	TestEqual(TEXT("Ending restores the original speed"), Movement->MaxWalkSpeed, Restored(), 0.01f);
	Driver.Active = FAIRequestID::InvalidRequest;

	// 경로 요청이 실패하면 그 지점을 기억하고 재시도 간격 동안 조회하지 않는다.
	Enemy->SetActorLocation(FVector(0, 0, 100));
	AI->BeginSearchSweep(Center);
	Driver.bFailRequests = true;
	Driver.Candidates = {Center + FVector(250, 0, 0)};
	Driver.SourceCalls = 0;
	AI->UpdateSearchSweep(0.1f);
	TestTrue(TEXT("A failed path request is recorded"), Sweep->GetLastMoveEnd() == EPDAISearchSweepMoveEnd::Failed);
	TestFalse(TEXT("A failed path request does not keep a destination"), Sweep->GetGoal().IsSet());
	TestTrue(TEXT("The failed destination is remembered to avoid repetition"),
		Driver.PreviousGoal().IsSet() && Driver.PreviousGoal()->Equals(Center + FVector(250, 0, 0)));
	TestEqual(TEXT("Path failure waits for the retry interval"), Driver.WaitSeconds(), Sweep->RetrySeconds, 0.01f);
	Update(0.2f);
	TestEqual(TEXT("No queries during the retry wait"), Driver.SourceCalls, 1);
	Driver.bFailRequests = false;

	// 후보가 없으면 제한된 횟수만 조회하고 다시 기다린다.
	Driver.SourceCalls = 0;
	AI->UpdateSearchSweep(Sweep->RetrySeconds);
	TestEqual(TEXT("Candidate attempts are bounded"), Driver.SourceCalls, UPDAISearchSweepComponent::MaxCandidateAttempts);
	TestTrue(TEXT("No candidates schedules a retry"), Driver.WaitSeconds() > 0.0f);
	AI->UpdateSearchSweep(0.1f);
	TestEqual(TEXT("No repeated query before the retry time"), Driver.SourceCalls, UPDAISearchSweepComponent::MaxCandidateAttempts);

	// 반경이 도착 허용 거리 이하이면 조회·요청 없이 후보 없음으로 재시도를 기다린다.
	Sweep->Radius = Sweep->AcceptanceRadius;
	Driver.Candidates = {Center + FVector(Sweep->AcceptanceRadius * 0.5f, 0, 0)};
	Driver.SourceCalls = 0;
	const int32 RequestsBeforeTinyRadius = Driver.Requests.Num();
	AI->UpdateSearchSweep(Sweep->RetrySeconds);
	TestEqual(TEXT("A too small radius does not query candidates"), Driver.SourceCalls, 0);
	TestEqual(TEXT("A too small radius does not request a move"), Driver.Requests.Num(), RequestsBeforeTinyRadius);
	TestTrue(TEXT("A too small radius schedules a retry"), Driver.WaitSeconds() > 0.0f);
	Sweep->Radius = DefaultRadius;

	// 몸이 이동해도 중심은 그대로이고 후보 범위는 고정 중심으로 본다.
	Enemy->SetActorLocation(FVector(250, 0, 100));
	Driver.Candidates = {Center + FVector(500, 0, 0), Center + FVector(-200, 0, 0)};
	Driver.SourceCalls = 0;
	AI->UpdateSearchSweep(Sweep->RetrySeconds);
	TestTrue(TEXT("The center does not follow the enemy"), Sweep->GetCenter().Equals(Center));
	TestEqual(TEXT("A point near the new position but outside the fixed radius is skipped"), Driver.SourceCalls, 2);
	TestEqual(TEXT("A move is requested to the valid point"), Driver.Requests.Num(), 3);

	// 다시 시작하면 진행 중인 자기 이동만 멈추고 기본 속도 저장값은 유지한다. 종료하면 원래 속도로 돌아간다.
	AI->BeginSearchSweep(Center);
	TestEqual(TEXT("Restarting stops only the own active move"), Driver.Stops, 1);
	TestEqual(TEXT("Restarting keeps the search speed"), Movement->MaxWalkSpeed, Sweep->Speed * Enemy->GetMoveSpeedScale(), 0.01f);
	AI->EndSearchSweep();
	TestEqual(TEXT("Ending after a restart restores the original speed"), Movement->MaxWalkSpeed, Restored(), 0.01f);
	TestFalse(TEXT("No destination remains"), Sweep->GetGoal().IsSet());
	Driver.SourceCalls = 0;
	Driver.Candidates = {Center + FVector(0, -250, 0)};
	AI->UpdateSearchSweep(1.0f);
	TestEqual(TEXT("An ended sweep does not query or move"), Driver.SourceCalls, 0);
	AI->EndSearchSweep();
	TestEqual(TEXT("A second end does not change the speed"), Movement->MaxWalkSpeed, Restored(), 0.01f);

	// 종료 시 진행 중인 자기 이동은 멈춘다.
	Enemy->SetActorLocation(FVector(0, 0, 100));
	AI->BeginSearchSweep(Center);
	Driver.Candidates = {Center + FVector(0, 250, 0)};
	AI->UpdateSearchSweep(0.1f);
	TestTrue(TEXT("Own move is active before ending"), Sweep->GetGoal().IsSet() && Driver.Active == Driver.MoveRequestID());
	AI->EndSearchSweep();
	TestEqual(TEXT("Ending stops the own active move"), Driver.Stops, 2);
	TestFalse(TEXT("No move remains after ending"), Driver.Active.IsValid());

	// 빙의가 바뀌면 이전 수색만 정리한다. 새 몸의 이동·속도는 건드리지 않는다.
	AI->BeginSearchSweep(Center);
	Driver.Candidates = {Center + FVector(0, 250, 0)};
	AI->UpdateSearchSweep(0.1f);
	const FAIRequestID MoveBeforeSwap = Driver.Active;
	UCharacterMovementComponent* OtherMovement = OtherBody->GetCharacterMovement();
	OtherMovement->MaxWalkSpeed = 333.0f * OtherBody->GetMoveSpeedScale();
	AI->SetPawn(OtherBody);
	AI->UpdateSearchSweep(0.1f);
	TestFalse(TEXT("A pawn change ends the previous sweep"), Sweep->IsSearching());
	TestEqual(TEXT("A pawn change does not stop the new pawn's movement"), Driver.Stops, 2);
	TestTrue(TEXT("The path following request is left to the new owner"), Driver.Active == MoveBeforeSwap);
	TestEqual(TEXT("The previous pawn's speed is restored"), Movement->MaxWalkSpeed, Restored(), 0.01f);
	TestEqual(TEXT("The new pawn's speed is untouched"), OtherMovement->MaxWalkSpeed, 333.0f * OtherBody->GetMoveSpeedScale(), 0.01f);
	AI->SetPawn(Enemy);
	Driver.Active = FAIRequestID::InvalidRequest;

	// 플레이어를 발견해 교전 시선으로 바뀌면 수색 이동·속도를 남기지 않는다.
	AI->BeginSearchSweep(Center);
	AI->CurrentTarget = Threat;
	AI->BeginCombatFocus();
	TestFalse(TEXT("Rediscovery ends the search sweep"), Sweep->IsSearching());
	TestEqual(TEXT("Rediscovery restores the speed"), Movement->MaxWalkSpeed, Restored(), 0.01f);
	AI->EndCombatFocus();
	AI->CurrentTarget = nullptr;

	// 사망 정리도 수색 이동과 속도를 정리한다.
	AI->BeginSearchSweep(Center);
	AI->OnControlledEnemyDied(nullptr);
	TestFalse(TEXT("Death cleanup ends the search sweep"), Sweep->IsSearching());
	TestEqual(TEXT("Death cleanup restores the speed"), Movement->MaxWalkSpeed, Restored(), 0.01f);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
