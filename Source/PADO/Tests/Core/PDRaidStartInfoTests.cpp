#if WITH_DEV_AUTOMATION_TESTS

#include "AIController.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/PlayerState.h"
#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidStartInfoTest, "PADO.Core.Raid.StartInfo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** @brief 실제 시작·늦은 구독·중간 이탈·귀환 재시도에서 고정 시작 정보의 수명을 검증합니다. */
bool FPDRaidStartInfoTest::RunTest(const FString& Parameters)
{
	for (int32 PlayerCount = 1; PlayerCount <= 4; ++PlayerCount)
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		if (!TestNotNull(TEXT("시작 정보 시험 월드"), World))
		{
			return false;
		}
		APDRaidGameMode* Mode = World->SpawnActor<APDRaidGameMode>();
		APDRaidGameState* State = World->SpawnActor<APDRaidGameState>();
		if (!Mode || !State)
		{
			AddError(TEXT("시작 정보 시험 액터 생성 실패"));
			PDTestWorldUtils::DestroyTestWorld(World);
			return false;
		}
		Mode->GameState = State;
		Mode->GameSession = World->SpawnActor<AGameSession>();
		if (!TestNotNull(TEXT("실제 시작 경로의 엔진 세션"), Mode->GameSession.Get()))
		{
			PDTestWorldUtils::DestroyTestWorld(World);
			return false;
		}
		Mode->RaidId = FGuid::NewGuid();
		auto SpawnPlacedEnemy = [World](int32 MinimumPlayers, float Offset)
		{
			const FTransform Transform(FVector(Offset, 0.0f, 100.0f));
			auto* Enemy = World->SpawnActorDeferred<APDRangedEnemy>(APDRangedEnemy::StaticClass(), Transform,
				nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (Enemy)
			{
				Enemy->MinimumStartingPlayers = MinimumPlayers;
				Enemy->AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
				Enemy->AIControllerClass = AAIController::StaticClass();
				Enemy->FinishSpawning(Transform);
				if (!Enemy->HasActorBegunPlay()) Enemy->DispatchBeginPlay();
			}
			return Enemy;
		};
		TArray<TWeakObjectPtr<APDRangedEnemy>> PartyEnemies;
		for (int32 Tier = 1; Tier <= 4; ++Tier)
		{
			APDRangedEnemy* Enemy = SpawnPlacedEnemy(Tier, Tier * 500.f);
			if (TestNotNull(TEXT("Placed enemy waiting for raid confirmation"), Enemy))
			{
				TestNull(TEXT("No AI possession during loading"), Enemy->GetController());
			}
			PartyEnemies.Add(Enemy);
		}
		State->PlayerArray.Reset();
		for (int32 Index = 0; Index < PlayerCount; ++Index)
		{
			APlayerState* Player = World->SpawnActor<APlayerState>();
			if (!TestNotNull(TEXT("시작 참가자"), Player))
			{
				PDTestWorldUtils::DestroyTestWorld(World);
				return false;
			}
			State->PlayerArray.AddUnique(Player);
		}
		FGuid ObservedRaidId = FGuid::NewGuid();
		int32 ObservedPlayerCount = -1;
		TestFalse(TEXT("시작 전 조회 거절"), State->TryGetRaidStartInfo(ObservedRaidId, ObservedPlayerCount));
		TestFalse(TEXT("거절 시 출력 ID 초기화"), ObservedRaidId.IsValid());
		TestEqual(TEXT("거절 시 출력 인원 초기화"), ObservedPlayerCount, 0);
		int32 NoticeCount = 0;
		const FDelegateHandle Handle = State->OnRaidStarted().AddLambda([&](const FGuid& Id, const int32 Count)
		{
			++NoticeCount;
			TestEqual(TEXT("알림의 레이드 ID"), Id, Mode->RaidId);
			TestEqual(TEXT("알림의 고정 인원"), Count, PlayerCount);
			TestTrue(TEXT("알림 안에서도 확정 정보 조회 가능"), State->TryGetRaidStartInfo(ObservedRaidId, ObservedPlayerCount));
			TestFalse(TEXT("콜백 재진입은 재발행하지 않음"), State->ConfirmRaidStart(Id, Count));
		});
		State->SetRaidStartPending(Mode->RaidId, true);
		TestFalse(TEXT("출격 기록 저장 대기는 시작 아님"), State->ConfirmRaidStart(Mode->RaidId, PlayerCount));
		Mode->StartMatch();
		TestEqual(TEXT("로딩·저장 게이트 미통과 시 알림 없음"), NoticeCount, 0);
		TestFalse(TEXT("저장 대기 중 조회 거절"), State->TryGetRaidStartInfo(ObservedRaidId, ObservedPlayerCount));
		State->SetRaidStartPending(Mode->RaidId, false);
		TestFalse(TEXT("다른 출격 ID 거절"), State->ConfirmRaidStart(FGuid::NewGuid(), PlayerCount));
		TestFalse(TEXT("유효하지 않은 ID 거절"), State->ConfirmRaidStart(FGuid(), PlayerCount));
		TestFalse(TEXT("0명 시작 거절"), State->ConfirmRaidStart(Mode->RaidId, 0));
		TestFalse(TEXT("음수 인원 거절"), State->ConfirmRaidStart(Mode->RaidId, -1));
		State->SetRole(ROLE_SimulatedProxy);
		TestFalse(TEXT("클라이언트 확정 거절"), State->ConfirmRaidStart(Mode->RaidId, PlayerCount));
		State->SetRole(ROLE_Authority);
		/** 저장 ACK 자체가 아니라 게이트 이후 엔진의 매치 상태 전환·시작 훅 연결을 재현합니다. */
		Mode->SetMatchState(MatchState::InProgress);
		for (int32 Index = 0; Index < PartyEnemies.Num(); ++Index)
		{
			const bool bIncluded = Index < PlayerCount;
			TestEqual(TEXT("Only the confirmed starting party's placements survive"), PartyEnemies[Index].IsValid(), bIncluded);
			if (bIncluded && PartyEnemies[Index].IsValid())
			{
				TestNotNull(TEXT("Included patrol gets its controller at raid start"), PartyEnemies[Index]->GetController());
			}
		}
		TestEqual(TEXT("실제 시작 알림 한 번"), NoticeCount, 1);
		State->OnRaidStarted().Remove(Handle);
		TestTrue(TEXT("늦게 연결해도 현재 정보 조회 가능"), State->TryGetRaidStartInfo(ObservedRaidId, ObservedPlayerCount));
		TestEqual(TEXT("보스 없는 맵의 고정 인원"), ObservedPlayerCount, PlayerCount);
		const FGuid OriginalRaidId = ObservedRaidId;
		APlayerState* DepartingPlayer = State->PlayerArray[0];
		State->BeginExtraction(DepartingPlayer, TEXT("Exit_A"), 5.0f, 10.0);
		State->CompleteExtraction(DepartingPlayer);
		State->MarkParticipantLeaving(DepartingPlayer);
		State->RemoveRaidParticipant(DepartingPlayer);
		State->PlayerArray.Remove(DepartingPlayer);
		APDRangedEnemy* LateEnemy = SpawnPlacedEnemy(PlayerCount, 3000.f);
		if (TestTrue(TEXT("Late streamed placement keeps original party size"), IsValid(LateEnemy)))
		{
			TestNotNull(TEXT("Late eligible placement can patrol"), LateEnemy->GetController());
		}
		/** 이동 실패 재개는 결과가 모두 정해지기 전이라도 참가자/상자를 재초기화하지 않습니다. */
		int32 RetryNotices = 0;
		const FDelegateHandle RetryHandle = State->OnRaidStarted().AddLambda([&](const FGuid&, int32) { ++RetryNotices; });
		Mode->RestoreAfterTravelFailure();
		Mode->HandleMatchHasStarted();
		TestEqual(TEXT("중간 이탈 후 명단을 다시 만들지 않음"), State->GetRaidParticipants().Num(), PlayerCount - 1);
		State->TryGetRaidStartInfo(ObservedRaidId, ObservedPlayerCount);
		TestEqual(TEXT("이탈·탈출·귀환 재개 후 고정 인원 유지"), ObservedPlayerCount, PlayerCount);
		TestEqual(TEXT("귀환 재개 후 시작 ID 유지"), ObservedRaidId, OriginalRaidId);
		TestEqual(TEXT("귀환 재개는 새 시작 알림 없음"), RetryNotices, 0);
		State->SetRaidStartPending(FGuid::NewGuid(), true);
		State->TryGetRaidStartInfo(ObservedRaidId, ObservedPlayerCount);
		TestEqual(TEXT("시작 이후 다른 출격 ID로 덮어쓰기 거절"), ObservedRaidId, OriginalRaidId);
		State->SetRole(ROLE_SimulatedProxy);
		TestFalse(TEXT("시작 이후에도 클라이언트 조회 거절"), State->TryGetRaidStartInfo(ObservedRaidId, ObservedPlayerCount));
		State->SetRole(ROLE_Authority);
		World->bIsTearingDown = true;
		TestFalse(TEXT("월드 종료 중 조회 거절"), State->TryGetRaidStartInfo(ObservedRaidId, ObservedPlayerCount));
		World->bIsTearingDown = false;
		APDRaidGameState* NextState = World->SpawnActor<APDRaidGameState>();
		if (TestNotNull(TEXT("새 레이드 상태"), NextState))
		{
			const FGuid NextRaidId = FGuid::NewGuid();
			int32 NextNotices = 0;
			const FDelegateHandle NextHandle = NextState->OnRaidStarted().AddLambda([&](const FGuid&, int32) { ++NextNotices; });
			NextState->SetRaidStartPending(NextRaidId, false);
			TestTrue(TEXT("다음 출격은 새 정보 확정 가능"), NextState->ConfirmRaidStart(NextRaidId, 1));
			TestEqual(TEXT("새 레이드 알림 한 번"), NextNotices, 1);
			NextState->OnRaidStarted().Remove(NextHandle);
		}
		State->OnRaidStarted().Remove(RetryHandle);
		PDTestWorldUtils::DestroyTestWorld(World);
	}
	return true;
}

#endif
