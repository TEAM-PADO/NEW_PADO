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
	/** @brief 옛 교환 완료 계약은 노출하지 않고 현재 종료 투표 계약만 유지합니다. */
	TestNull(TEXT("옛 교환 완료 상태 필드 제거"), FindFProperty<FProperty>(FPDStationParticipant::StaticStruct(), TEXT("bExchangeComplete")));
	TestNull(TEXT("옛 전원 교환 완료 조회 제거"), APDStationGameState::StaticClass()->FindFunctionByName(TEXT("AreAllExchangesComplete")));
	TestNull(TEXT("옛 교환 완료 요청 제거"), APDPlayerController::StaticClass()->FindFunctionByName(TEXT("RequestConfirmStationExchange")));
	TestNotNull(TEXT("현재 종료 투표 요청 유지"), APDPlayerController::StaticClass()->FindFunctionByName(TEXT("RequestRespondStationExitVote")));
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
		TestFalse(TEXT("빈 명단은 전원 투표 동의 아님"), State->AreAllExitVotesAgreed());
		Snapshot.Phase = EPDStationPhase::StationOpen;
		Snapshot.bAdmissionOpen = true;
		FPDStationParticipant First;
		First.PlayerState = Host;
		First.bHost = true;
		First.bReady = true;
		First.ExitVoteResponse = EPDStationExitVoteResponse::Agree;
		FPDStationParticipant Second;
		Second.PlayerState = Guest;
		Second.bReady = true;
		Snapshot.Participants = {First, Second};
		Snapshot.SelectedRegionId = TEXT("TestRegion");
		FPDStationRegionState& Region = Snapshot.Regions.AddDefaulted_GetRef();
		Region.Access.RegionId = Snapshot.SelectedRegionId;
		Region.Access.Code = EPDRegionAccessCode::Allowed;
		Snapshot.ExitVoteId = FGuid::NewGuid();
		Snapshot.ExitVoteState = EPDStationExitVoteState::Voting;
		TestFalse(TEXT("한 명만 동의하면 종료 조건 미충족"), State->AreAllExitVotesAgreed());
		TestTrue(TEXT("정상 준비는 출격 허용"), State->CanHostStartRaid());
		Snapshot.Participants[1].ExitVoteResponse = EPDStationExitVoteResponse::Agree;
		TestTrue(TEXT("현재 투표 전원 동의"), State->AreAllExitVotesAgreed());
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
		TestFalse(TEXT("미유효 참가자를 전원 동의로 오인하지 않음"), State->AreAllExitVotesAgreed());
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
		TestFalse(TEXT("초기화 전 투표 응답 거절"), Mode->TryRespondExitVote(Controller, FGuid::NewGuid(), true, Error));
		TestFalse(TEXT("초기화 전 투표 취소 거절"), Mode->TryCancelExitVote(Controller, FGuid::NewGuid(), Error));
		TestFalse(TEXT("초기화 전 나가기 거절"), Mode->TryLeaveStation(Controller, Error));
	}
	const UFunction* Server = APDPlayerController::StaticClass()->FindFunctionByName(TEXT("ServerLeaveStation"));
	const UFunction* Client = APDPlayerController::StaticClass()->FindFunctionByName(TEXT("ClientReturnToMainMenu"));
	if (TestNotNull(TEXT("서버 종료 요청 RPC"), Server) && TestNotNull(TEXT("소유자 복귀 RPC"), Client))
	{
		TestTrue(TEXT("종료 요청은 서버 Reliable"), Server->HasAllFunctionFlags(static_cast<EFunctionFlags>(FUNC_Net | FUNC_NetReliable | FUNC_NetServer)));
		TestTrue(TEXT("복귀 통지는 클라이언트 Reliable"), Client->HasAllFunctionFlags(static_cast<EFunctionFlags>(FUNC_Net | FUNC_NetReliable | FUNC_NetClient)));
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationExitVoteRulesTest, "PADO.Core.Station.ExitVoteRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 서버 투표의 만료·재요청·늦은 응답·취소 권한과 복제용 상태를 검증합니다. */
bool FPDStationExitVoteRulesTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("투표 시험 월드"), World))
	{
		return false;
	}
	APDStationGameMode* Mode = World->SpawnActor<APDStationGameMode>();
	APDStationGameState* State = World->SpawnActor<APDStationGameState>();
	APDPlayerController* Host = World->SpawnActor<APDPlayerController>();
	APDPlayerController* Guest = World->SpawnActor<APDPlayerController>();
	Host->PlayerState = World->SpawnActor<APlayerState>();
	Guest->PlayerState = World->SpawnActor<APlayerState>();
	Mode->GameState = State;
	Mode->HostController = Host;
	FPDStationParticipant First;
	First.PlayerState = Host->PlayerState;
	First.bHost = true;
	FPDStationParticipant Second;
	Second.PlayerState = Guest->PlayerState;
	State->Snapshot.Participants = {First, Second};
	FString Error;
	TestTrue(TEXT("호스트 투표 시작"), Mode->BeginExitVote(Error));
	const FGuid FirstVote = State->Snapshot.ExitVoteId;
	TestEqual(TEXT("호스트 자동 동의"), State->Snapshot.Participants[0].ExitVoteResponse, EPDStationExitVoteResponse::Agree);
	TestEqual(TEXT("참가자는 미응답"), State->Snapshot.Participants[1].ExitVoteResponse, EPDStationExitVoteResponse::Pending);
	TestEqual(TEXT("30초 투표"), State->Snapshot.ExitVoteEndServerTime - State->GetServerWorldTimeSeconds(), 30.0);
	TestFalse(TEXT("투표 중에는 종료 상태가 아님"), State->IsPlayerExiting(Host->PlayerState));
	TestTrue(TEXT("투표 중 준비 전 교환 유지"), State->CanExchangeItems(Guest->PlayerState));
	TestFalse(TEXT("투표 중 중복 시작 거절"), Mode->BeginExitVote(Error));
	TestFalse(TEXT("다른 투표 ID 응답 거절"), Mode->TryRespondExitVote(Guest, FGuid::NewGuid(), true, Error));
	TestFalse(TEXT("참가자는 호스트 투표 취소 불가"), Mode->TryCancelExitVote(Guest, FirstVote, Error));
	TestTrue(TEXT("반대 응답"), Mode->TryRespondExitVote(Guest, FirstVote, false, Error));
	TestEqual(TEXT("반대 즉시 부결"), State->Snapshot.ExitVoteState, EPDStationExitVoteState::Rejected);
	TestEqual(TEXT("10초 재요청 제한"), State->Snapshot.NextExitVoteAllowedServerTime - State->GetServerWorldTimeSeconds(), 10.0);
	TestFalse(TEXT("부결 직후 재요청 거절"), Mode->BeginExitVote(Error));
	TestFalse(TEXT("부결 투표의 늦은 동의 거절"), Mode->TryRespondExitVote(Guest, FirstVote, true, Error));
	State->Snapshot.NextExitVoteAllowedServerTime = 0.0;
	TestTrue(TEXT("대기 후 새 투표"), Mode->BeginExitVote(Error));
	TestTrue(TEXT("새 투표 ID 발급"), State->Snapshot.ExitVoteId != FirstVote);
	TestFalse(TEXT("이전 투표 동의로 새 투표 승인 불가"), Mode->TryRespondExitVote(Guest, FirstVote, true, Error));
	TestTrue(TEXT("호스트 현재 투표 취소"), Mode->TryCancelExitVote(Host, State->Snapshot.ExitVoteId, Error));
	TestEqual(TEXT("취소 상태 공개"), State->Snapshot.ExitVoteState, EPDStationExitVoteState::Cancelled);
	State->Snapshot.NextExitVoteAllowedServerTime = 0.0;
	Mode->BeginExitVote(Error);
	State->Snapshot.ExitVoteEndServerTime = State->GetServerWorldTimeSeconds();
	TestFalse(TEXT("만료 순간 동의 거절"), Mode->TryRespondExitVote(Guest, State->Snapshot.ExitVoteId, true, Error));
	TestEqual(TEXT("미응답 만료"), State->Snapshot.ExitVoteState, EPDStationExitVoteState::TimedOut);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationExitVoteBoundaryTest, "PADO.Core.Station.ExitVoteBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 신규 합류·개인 이탈·출격 무효화와 전원 동의·1인 즉시 승인을 검증합니다. */
bool FPDStationExitVoteBoundaryTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("경계 시험 월드"), World))
	{
		return false;
	}
	APDStationGameMode* Mode = World->SpawnActor<APDStationGameMode>();
	APDStationGameState* State = World->SpawnActor<APDStationGameState>();
	APDPlayerController* Host = World->SpawnActor<APDPlayerController>();
	APDPlayerController* Guest = World->SpawnActor<APDPlayerController>();
	Host->PlayerState = World->SpawnActor<APlayerState>();
	Guest->PlayerState = World->SpawnActor<APlayerState>();
	Mode->GameState = State;
	World->SetGameState(State);
	Mode->HostController = Host;
	FPDStationParticipant First;
	First.PlayerState = Host->PlayerState;
	First.bHost = true;
	FPDStationParticipant Second;
	Second.PlayerState = Guest->PlayerState;
	State->Snapshot.Participants = {First, Second};
	FString Error;
	Mode->BeginExitVote(Error);
	APDPlayerController* Newcomer = World->SpawnActor<APDPlayerController>();
	Newcomer->PlayerState = World->SpawnActor<APlayerState>();
	Mode->RegisterStationParticipant(Newcomer);
	TestEqual(TEXT("신규 합류 시 투표 취소"), State->Snapshot.ExitVoteState, EPDStationExitVoteState::ParticipantJoined);
	TestEqual(TEXT("새 참가자 포함"), State->Snapshot.Participants.Num(), 3);
	TestTrue(TEXT("합류 취소도 재요청 제한"), State->GetExitVoteRetryRemainingSeconds() > 0.0f);
	State->Snapshot.Participants.Pop();
	State->Snapshot.NextExitVoteAllowedServerTime = 0.0;
	Mode->BeginExitVote(Error);
	TestTrue(TEXT("투표 중에는 캠프 상태 유지"), State->IsPlayerInCamp(Host->PlayerState));
	Mode->MarkTravelToRaid();
	TestEqual(TEXT("출격 시 투표 무효화"), State->Snapshot.ExitVoteState, EPDStationExitVoteState::Invalidated);
	TestFalse(TEXT("실제 이동 요청 전 캠프 상태 해제"), State->IsPlayerInCamp(Host->PlayerState));
	Mode->RestoreAfterTravelFailure();
	TestTrue(TEXT("이동 실패 복구 시 캠프 상태 재진입"), State->IsPlayerInCamp(Host->PlayerState));
	Mode->BeginExitVote(Error);
	TestTrue(TEXT("참가자 동의 승인"), Mode->TryRespondExitVote(Guest, State->Snapshot.ExitVoteId, true, Error));
	TestEqual(TEXT("전원 동의 시 승인"), State->Snapshot.ExitVoteState, EPDStationExitVoteState::Approved);
	TestEqual(TEXT("저장 완료 없이 Closing 진입"), State->Snapshot.Phase, EPDStationPhase::Closing);
	TestTrue(TEXT("실제 종료 승인 후 행동 차단"), State->IsPlayerExiting(Host->PlayerState));
	TestFalse(TEXT("전체 종료 승인 시 호스트 캠프 상태 해제"), State->IsPlayerInCamp(Host->PlayerState));
	TestFalse(TEXT("전체 종료 승인 시 참가자 캠프 상태 해제"), State->IsPlayerInCamp(Guest->PlayerState));
	State->Snapshot.Phase = EPDStationPhase::StationOpen;
	State->Snapshot.Participants[0].bLeaving = false;
	State->Snapshot.Participants[1].bLeaving = false;
	Mode->Exits.Reset();
	Mode->BeginExitVote(Error);
	Mode->BeginStationExit(Guest, false);
	TestEqual(TEXT("개인 이탈 승인 직후에도 투표는 진행 중"), State->Snapshot.ExitVoteState, EPDStationExitVoteState::Voting);
	TestFalse(TEXT("개인 이탈자의 캠프 상태만 해제"), State->IsPlayerInCamp(Guest->PlayerState));
	TestTrue(TEXT("남은 플레이어의 캠프 상태는 유지"), State->IsPlayerInCamp(Host->PlayerState));
	Mode->AdvanceExitVote();
	TestEqual(TEXT("이탈자 제외 후 남은 호스트 동의로 승인"), State->Snapshot.ExitVoteState, EPDStationExitVoteState::Approved);
	State->Snapshot.Phase = EPDStationPhase::StationOpen;
	State->Snapshot.Participants.SetNum(1);
	State->Snapshot.Participants[0].bLeaving = false;
	Mode->Exits.Reset();
	Mode->BeginExitVote(Error);
	TestEqual(TEXT("1인 호스트는 즉시 승인"), State->Snapshot.ExitVoteState, EPDStationExitVoteState::Approved);
	const UFunction* Response = APDPlayerController::StaticClass()->FindFunctionByName(TEXT("ServerRespondStationExitVote"));
	const UFunction* Cancel = APDPlayerController::StaticClass()->FindFunctionByName(TEXT("ServerCancelStationExitVote"));
	if (TestNotNull(TEXT("응답 RPC"), Response) && TestNotNull(TEXT("취소 RPC"), Cancel))
	{
		TestTrue(TEXT("응답은 소유자 Server Reliable"), Response->HasAllFunctionFlags(static_cast<EFunctionFlags>(FUNC_Net | FUNC_NetReliable | FUNC_NetServer)));
		TestTrue(TEXT("취소는 소유자 Server Reliable"), Cancel->HasAllFunctionFlags(static_cast<EFunctionFlags>(FUNC_Net | FUNC_NetReliable | FUNC_NetServer)));
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
