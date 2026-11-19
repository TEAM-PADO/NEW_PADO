#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyHitCoverTest, "PADO.AI.RangedEnemy.UnseenHitCover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRangedEnemyHitCoverTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("피격 대응 시험 월드"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDRangedEnemy* Enemy = World->SpawnActor<APDRangedEnemy>(Spawn);
	APDRangedEnemyController* AI = World->SpawnActor<APDRangedEnemyController>(Spawn);
	ACharacter* Attacker = World->SpawnActor<ACharacter>(Spawn);
	APlayerController* Player = World->SpawnActor<APlayerController>(Spawn);
	if (!Enemy || !AI || !Attacker || !Player)
	{
		AddError(TEXT("피격 대응 시험 액터 생성 실패"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	// StateTree 에셋/에디터 연결 없이 피격 판단 경계만 검증한다.
	AI->SetPawn(Enemy);
	Player->Possess(Attacker);
	Attacker->SetActorLocation(FVector(500, 0, 100));
	int32 Decisions = 0;
	const FDelegateHandle Listener = AI->OnDecisionChanged.AddLambda([&Decisions]() { ++Decisions; });
	AI->GetCoverComponent()->SelectedCover.HideLocation = FVector(10, 20, 0);
	AI->GetCoverComponent()->CoverSearchStatus = EPDAICoverSearchStatus::Ready;

	AI->RecordHitDirection(nullptr);
	TestFalse(TEXT("잘못된 공격자는 대응을 시작하지 않음"), AI->HasHitDirectionToInvestigate());
	AI->RecordHitDirection(Attacker);
	const FVector Recorded = AI->GetHitDirectionLocation();
	const FVector RecordedEye = AI->HitThreatEyeLocation;
	TestTrue(TEXT("보지 못한 공격 방향을 기록"), Recorded.Equals(Attacker->GetActorLocation()));
	TestNull(TEXT("피격만으로 현재 표적을 생성하지 않음"), AI->GetCurrentTarget());
	TestTrue(TEXT("EQS가 없으면 직접 접근을 위한 탐색 실패 상태"), AI->HasHitCoverSearchFailed());
	TestTrue(TEXT("실패해도 돌아볼 방향은 유지"), AI->HasHitDirectionToInvestigate());
	TestTrue(TEXT("교전용 선정 결과를 덮어쓰지 않음"), AI->GetCoverComponent()->SelectedCover.HideLocation.Equals(FVector(10, 20, 0)));
	TestEqual(TEXT("교전용 탐색 상태를 덮어쓰지 않음"), AI->GetCoverSearchStatus(), EPDAICoverSearchStatus::Ready);
	const int32 BeforeRepeatedHit = Decisions;
	Attacker->SetActorLocation(FVector(900, 200, 100));
	TestTrue(TEXT("재피격 전에는 이동한 공격자를 추적하지 않음"), AI->GetHitDirectionLocation().Equals(Recorded));
	TestTrue(TEXT("재피격 전 눈 위치도 스냅샷 유지"), AI->HitThreatEyeLocation.Equals(RecordedEye));
	const uint32 PreviousRevision = AI->GetHitRevision();
	AI->RecordHitDirection(Attacker);
	TestTrue(TEXT("재피격 순간의 위치로 갱신"), AI->GetHitDirectionLocation().Equals(Attacker->GetActorLocation()));
	const FVector UpdatedEye = AI->HitThreatEyeLocation;
	TestEqual(TEXT("재피격으로 새 판단 세대 생성"), AI->GetHitRevision(), PreviousRevision + 1);
	TestEqual(TEXT("재피격으로 상태 재평가 방송"), Decisions, BeforeRepeatedHit + 1);
	Attacker->SetActorLocation(FVector(1400, 400, 100));
	AI->GetCoverComponent()->HitCoverQueryID = 77;
	AI->GetCoverComponent()->HitCoverSearchStatus = EPDAICoverSearchStatus::Searching;
	FVector QueryThreat;
	TestTrue(TEXT("피격 쿼리에만 기록한 위협 위치 제공"), AI->GetHitCoverQueryThreat(77, QueryThreat));
	TestTrue(TEXT("EQS도 이동한 공격자가 아닌 마지막 피격 순간 눈 위치 사용"), QueryThreat.Equals(UpdatedEye));
	TestFalse(TEXT("다른 쿼리에는 피격 정보를 섞지 않음"), AI->GetHitCoverQueryThreat(78, QueryThreat));
	AI->GetCoverComponent()->HitCoverQueryID = INDEX_NONE;
	AI->GetCoverComponent()->HitCoverSearchStatus = EPDAICoverSearchStatus::Failed;

	// 완료된/취소된 EQS의 늦은 결과는 새로운 대응에 반영되지 않아야 한다.
	TSharedPtr<FEnvQueryResult> Late = MakeShared<FEnvQueryResult>();
	Late->QueryID = 123;
	AI->GetCoverComponent()->OnHitCoverQueryFinished(Late);
	TestTrue(TEXT("늦은 쿼리 결과를 무시"), AI->HasHitCoverSearchFailed());
	AI->ClearHitDirectionInvestigation();
	TestFalse(TEXT("경계 완료 시 피격 정보 소비"), AI->HasHitDirectionToInvestigate());
	TestFalse(TEXT("경계 완료 시 실패 상태도 정리"), AI->HasHitCoverSearchFailed());
	AI->RecordHitDirection(Attacker);
	TestTrue(TEXT("대응 완료 뒤의 새 피격은 새 위치로 처리"), AI->GetHitDirectionLocation().Equals(Attacker->GetActorLocation()));

	AI->CurrentTarget = Attacker;
	AI->ResetHitCoverSearch();
	const FVector BeforeVisibleHit = AI->GetHitDirectionLocation();
	Attacker->SetActorLocation(FVector(1200, 0, 100));
	AI->RecordHitDirection(Attacker);
	TestFalse(TEXT("관측된 표적이 있으면 피격 엄폐를 선택하지 않음"), AI->HasSelectedHitCover());
	TestTrue(TEXT("관측 중 피격은 기존 교전에 양보"), AI->GetHitDirectionLocation().Equals(BeforeVisibleHit));

	AI->OnDecisionChanged.Remove(Listener);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
