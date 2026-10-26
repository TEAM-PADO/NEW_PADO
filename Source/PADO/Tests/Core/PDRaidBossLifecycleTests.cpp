#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "AI/Boss/BigOne/PDBigOne.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameSession.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidBossLifecycleTest, "PADO.Core.Raid.BossLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 실제 시작의 인원별 보스 초기화와 개인 탈출·전체 종료·귀환 재시도 경계를 검증합니다. */
bool FPDRaidBossLifecycleTest::RunTest(const FString& Parameters)
{
	for (int32 PlayerCount = 1; PlayerCount <= 4; ++PlayerCount)
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		if (!TestNotNull(TEXT("보스 연동 시험 월드"), World))
		{
			return false;
		}
		APDRaidGameMode* Mode = World->SpawnActor<APDRaidGameMode>();
		APDRaidGameState* State = World->SpawnActor<APDRaidGameState>();
		APDBigOne* Boss = World->SpawnActor<APDBigOne>();
		if (!Mode || !State || !Boss)
		{
			AddError(TEXT("보스 연동 시험 액터 생성 실패"));
			PDTestWorldUtils::DestroyTestWorld(World);
			return false;
		}
		Mode->GameState = State;
		Mode->GameSession = World->SpawnActor<AGameSession>();
		if (!TestNotNull(TEXT("엔진 매치 시작용 세션"), Mode->GameSession.Get()))
		{
			PDTestWorldUtils::DestroyTestWorld(World);
			return false;
		}
		State->PlayerArray.Reset();
		for (int32 Index = 0; Index < PlayerCount; ++Index)
		{
			APlayerState* Player = World->SpawnActor<APlayerState>();
			if (!Player)
			{
				AddError(TEXT("시험 참가자 생성 실패"));
				PDTestWorldUtils::DestroyTestWorld(World);
				return false;
			}
			State->PlayerArray.AddUnique(Player);
		}
		UPDAbilitySystemComponent* ASC = Boss->FindComponentByClass<UPDAbilitySystemComponent>();
		if (!TestNotNull(TEXT("기존 보스 ASC"), ASC))
		{
			PDTestWorldUtils::DestroyTestWorld(World);
			return false;
		}
		Boss->InitializeAbilitySystem(ASC, Boss);
		TestEqual(TEXT("실제 시작 전에는 보스 인원 미설정"), Boss->GetStartingPlayerCount(), 0);
		Mode->RaidId = FGuid::NewGuid();
		Mode->HandleMatchHasStarted();
		TestEqual(TEXT("최종 시작 참가자 수 전달"), Boss->GetStartingPlayerCount(), PlayerCount);
		TestEqual(TEXT("동일 인스턴스를 종료 대상으로 보관"), Mode->RaidBosses.Num(), 1);
		const float ExpectedHealth = 1200.0f + (PlayerCount - 1) * 600.0f;
		TestEqual(TEXT("보스 기존 인원별 최대 체력 적용"),
			ASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute()), ExpectedHealth);

		ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 500.0f);
		Mode->InitializeRaidBosses();
		TestEqual(TEXT("중복 초기화로 체력을 회복하지 않음"),
			ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 500.0f);
		TestEqual(TEXT("같은 보스를 중복 보관하지 않음"), Mode->RaidBosses.Num(), 1);

		/** 실제 맵 이동 대신 결과 확정 뒤의 재시도 대기 상태를 재현합니다. */
		Mode->bReturnRequested = true;
		for (int32 Index = 0; Index < PlayerCount; ++Index)
		{
			State->BeginExtraction(State->PlayerArray[Index], TEXT("Exit_A"), 5.0f, 10.0);
			State->CompleteExtraction(State->PlayerArray[Index]);
			Mode->FinalizeRaidIfResolved();
			TestEqual(TEXT("남은 참가자가 있으면 보스 유지, 마지막 결과에서만 종료"),
				Boss->GetEncounterPhase() == EPDBossEncounterPhase::RaidEnded, Index == PlayerCount - 1);
		}
		Mode->RestoreAfterTravelFailure();
		Mode->HandleMatchHasStarted();
		TestEqual(TEXT("귀환 실패 뒤에도 보스는 종료 상태 유지"), Boss->GetEncounterPhase(), EPDBossEncounterPhase::RaidEnded);
		FGuid StartedRaidId;
		int32 StartingPlayerCount = 0;
		TestTrue(TEXT("귀환 재시도에도 시작 정보 유지"), State->TryGetRaidStartInfo(StartedRaidId, StartingPlayerCount));
		TestEqual(TEXT("귀환 재시도는 시작 인원을 변경하지 않음"), StartingPlayerCount, PlayerCount);

		/** 별도 전체 종료 경로도 같은 인스턴스를 정리하며 파괴된 보스는 안전하게 건너뜁니다. */
		Boss->Destroy();
		APDBigOne* ClosingBoss = World->SpawnActor<APDBigOne>();
		APDRaidGameMode* ClosingMode = World->SpawnActor<APDRaidGameMode>();
		if (TestNotNull(TEXT("호스트 종료 시험 모드"), ClosingMode)
			&& TestNotNull(TEXT("호스트 종료 시험 보스"), ClosingBoss))
		{
			UPDAbilitySystemComponent* ClosingASC = ClosingBoss->FindComponentByClass<UPDAbilitySystemComponent>();
			ClosingBoss->InitializeAbilitySystem(ClosingASC, ClosingBoss);
			ClosingMode->GameState = State;
			ClosingMode->InitializeRaidBosses();
			ClosingMode->BeginHostRaidExit(nullptr, false);
			TestTrue(TEXT("호스트 전체 종료에서 보스 종료 경로 실행"), ClosingMode->bRaidBossesEnded);
			TestEqual(TEXT("호스트 전체 종료는 실제 보스 행동 종료 요청"),
				ClosingBoss->GetEncounterPhase(), EPDBossEncounterPhase::RaidEnded);
			ClosingBoss->Destroy();
			ClosingMode->EndRaidBosses();
		}
		APDRaidGameMode* EmptyMode = World->SpawnActor<APDRaidGameMode>();
		if (TestNotNull(TEXT("보스 없는 맵 시험 모드"), EmptyMode))
		{
			EmptyMode->GameState = State;
			EmptyMode->InitializeRaidBosses();
			TestTrue(TEXT("보스 없는 맵도 기존 시작 정보 사용"), EmptyMode->bRaidBossesInitialized);
			TestTrue(TEXT("보스 없는 맵은 빈 종료 목록"), EmptyMode->RaidBosses.IsEmpty());
			EmptyMode->EndRaidBosses();
		}
		PDTestWorldUtils::DestroyTestWorld(World);
	}
	return true;
}

#endif
