#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Station/PDStationGameMode.h"
#include "Character/PDPlayerController.h"
#include "GameFramework/PlayerState.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationExitStateTest, "PADO.Core.Station.ExitState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 종료 상태의 조회와 준비·교환 판정을 검증합니다. 실제 Steam 이탈은 별도 시험합니다. */
bool FPDStationExitStateTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("시험 월드"), World))
	{
		return false;
	}
	APDStationGameState* State = World->SpawnActor<APDStationGameState>();
	APlayerState* Host = World->SpawnActor<APlayerState>();
	APlayerState* Guest = World->SpawnActor<APlayerState>();
	FStructProperty* Property = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"));
	if (State && Host && Guest && TestNotNull(TEXT("복제 스냅샷 속성"), Property))
	{
		FPDStationSnapshot& Snapshot = *Property->ContainerPtrToValuePtr<FPDStationSnapshot>(State);
		TestFalse(TEXT("빈 명단은 전원 교환 완료 아님"), State->AreAllExchangesComplete());
		Snapshot.Phase = EPDStationPhase::StationOpen;
		Snapshot.bAdmissionOpen = true;
		FPDStationParticipant First;
		First.PlayerState = Host;
		First.bHost = true;
		First.bReady = true;
		First.bExchangeComplete = true;
		FPDStationParticipant Second;
		Second.PlayerState = Guest;
		Second.bReady = true;
		Snapshot.Participants = {First, Second};
		TestFalse(TEXT("한 명만 완료하면 종료 조건 미충족"), State->AreAllExchangesComplete());
		TestTrue(TEXT("정상 준비는 출격 허용"), State->CanHostStartRaid());
		Snapshot.Participants[1].bExchangeComplete = true;
		TestTrue(TEXT("전원 교환 완료"), State->AreAllExchangesComplete());
		Snapshot.Participants[1].bLeaving = true;
		Snapshot.Participants[1].bReady = false;
		TestTrue(TEXT("나가는 본인의 종료 상태"), State->IsPlayerExiting(Guest));
		TestFalse(TEXT("남은 호스트는 종료 아님"), State->IsPlayerExiting(Host));
		TestFalse(TEXT("나가는 동안 교환 불가"), State->CanExchangeItems(Guest));
		TestFalse(TEXT("나가는 참가자를 제외하여 출격할 수 없음"), State->CanHostStartRaid());
		Snapshot.Phase = EPDStationPhase::Closing;
		TestTrue(TEXT("전체 Closing에서 호스트도 종료 상태"), State->IsPlayerExiting(Host));
		TestFalse(TEXT("전체 Closing에서 교환 불가"), State->CanExchangeItems(Host));
		Snapshot.Participants[1].PlayerState = nullptr;
		Snapshot.Participants[1].bLeaving = false;
		TestFalse(TEXT("미유효 참가자를 전원 완료로 오인하지 않음"), State->AreAllExchangesComplete());
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationExitBoundaryTest, "PADO.Core.Station.ExitBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 초기화 전 요청을 안전하게 거절하고 종료 RPC의 방향을 검증합니다. */
bool FPDStationExitBoundaryTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("시험 월드"), World))
	{
		return false;
	}
	APDStationGameMode* Mode = World->SpawnActor<APDStationGameMode>();
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	FString Error;
	if (TestNotNull(TEXT("정거장 규칙"), Mode) && TestNotNull(TEXT("Controller"), Controller))
	{
		TestFalse(TEXT("초기화 전 교환 완료 거절"), Mode->TryConfirmExchange(Controller, Error));
		TestFalse(TEXT("초기화 전 나가기 거절"), Mode->TryLeaveStation(Controller, Error));
	}
	const UFunction* Server = APDPlayerController::StaticClass()->FindFunctionByName(TEXT("ServerLeaveStation"));
	const UFunction* Client = APDPlayerController::StaticClass()->FindFunctionByName(TEXT("ClientReturnToPersonalBase"));
	if (TestNotNull(TEXT("서버 종료 요청 RPC"), Server) && TestNotNull(TEXT("소유자 복귀 RPC"), Client))
	{
		TestTrue(TEXT("종료 요청은 서버 Reliable"), Server->HasAllFunctionFlags(static_cast<EFunctionFlags>(FUNC_Net | FUNC_NetReliable | FUNC_NetServer)));
		TestTrue(TEXT("복귀 통지는 클라이언트 Reliable"), Client->HasAllFunctionFlags(static_cast<EFunctionFlags>(FUNC_Net | FUNC_NetReliable | FUNC_NetClient)));
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
