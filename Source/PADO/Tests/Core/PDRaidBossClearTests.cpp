#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "AI/Boss/BigOne/PDBigOne.h"
#include "AI/Boss/Octo/PDOcto.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "GameFramework/PlayerState.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidBossClearTest, "PADO.Core.Raid.BossClear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 최종 보스 처치가 레이드 클리어로 이어지는 설정과 상태 전이 경계를 검증합니다. */
bool FPDRaidBossClearTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("옥토 처치는 레이드를 종료"), GetDefault<APDOcto>()->EndsRaidOnDeath());
	TestFalse(TEXT("일반 보스 처치는 레이드를 종료하지 않음"), GetDefault<APDBigOne>()->EndsRaidOnDeath());

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("시험 월드"), World))
	{
		return false;
	}
	APDRaidGameMode* Mode = World->SpawnActor<APDRaidGameMode>();
	APDRaidGameState* State = World->SpawnActor<APDRaidGameState>();
	APlayerState* Active = World->SpawnActor<APlayerState>();
	APlayerState* Waiting = World->SpawnActor<APlayerState>();
	if (TestNotNull(TEXT("레이드 모드"), Mode) && TestNotNull(TEXT("레이드 상태"), State)
		&& TestNotNull(TEXT("활동 참가자"), Active) && TestNotNull(TEXT("대기 참가자"), Waiting))
	{
		Mode->GameState = State;
		State->InitializeRaidParticipants({Active, Waiting});

		TestFalse(TEXT("일반 완료는 활동 중 참가자를 탈출시키지 않음"), State->CompleteExtraction(Active));
		TestTrue(TEXT("보스 클리어 완료는 활동 중 참가자도 탈출"), State->CompleteExtraction(Active, true));
		TestEqual(TEXT("보스 클리어 참가자는 정상 탈출 상태"),
			State->FindRaidParticipant(Active)->State, EPDRaidParticipantState::Extracted);
		TestFalse(TEXT("보스 클리어 완료도 중복 확정 거절"), State->CompleteExtraction(Active, true));

		TestTrue(TEXT("탈출 대기 시작"), State->BeginExtraction(Waiting, TEXT("Exit_A"), 5.0f, 10.0));
		TestTrue(TEXT("보스 클리어는 탈출 대기 참가자도 확정"), State->CompleteExtraction(Waiting, true));

		TestFalse(TEXT("보스 처치 전에는 클리어 확정 거절"), Mode->IsRaidBossClearStarted());
		TestFalse(TEXT("보스 처치 없이 클리어 확정 호출 거절"), Mode->CompleteRaidBossClear());
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
