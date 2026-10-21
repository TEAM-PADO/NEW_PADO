#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameState.h"
#include "GameFramework/PlayerState.h"
#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCampContextStateTest, "PADO.Core.Camp.ContextState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 기존 복제 상태만으로 준비·투표·전환·이탈·다른 월드를 구분하며 새 복제 값은 만들지 않습니다. */
bool FPDCampContextStateTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("캠프 상태 시험 월드"), World))
	{
		return false;
	}
	APDStationGameState* Camp = World->SpawnActor<APDStationGameState>();
	APlayerState* Player = World->SpawnActor<APlayerState>();
	APlayerState* Unregistered = World->SpawnActor<APlayerState>();
	FStructProperty* Property = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"));
	if (!TestNotNull(TEXT("캠프 GameState"), Camp) || !TestNotNull(TEXT("참가자"), Player)
		|| !TestNotNull(TEXT("미등록 참가자"), Unregistered) || !TestNotNull(TEXT("기존 스냅샷"), Property))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	World->SetGameState(Camp);
	FPDStationSnapshot& Snapshot = *Property->ContainerPtrToValuePtr<FPDStationSnapshot>(Camp);
	TestFalse(TEXT("null 참가자는 캠프 상태 아님"), Camp->IsPlayerInCamp(nullptr));
	TestFalse(TEXT("명단에 없는 참가자는 캠프 상태 아님"), Camp->IsPlayerInCamp(Player));
	FPDStationParticipant& Entry = Snapshot.Participants.AddDefaulted_GetRef();
	Entry.PlayerState = Player;
	TestTrue(TEXT("기본 열린 캠프의 등록 참가자"), Camp->IsPlayerInCamp(Player));
	TestFalse(TEXT("같은 월드라도 미등록이면 거절"), Camp->IsPlayerInCamp(Unregistered));
	Entry.bReady = true;
	TestTrue(TEXT("준비 완료도 캠프 상태 유지"), Camp->IsPlayerInCamp(Player));
	TestFalse(TEXT("캠프 상태가 교환 허가를 의미하지 않음"), Camp->CanExchangeItems(Player));
	Snapshot.ExitVoteState = EPDStationExitVoteState::Voting;
	TestTrue(TEXT("종료 투표만으로는 캠프 상태를 끄지 않음"), Camp->IsPlayerInCamp(Player));
	Entry.bLeaving = true;
	TestFalse(TEXT("개인 나가기 승인부터 캠프 상태 해제"), Camp->IsPlayerInCamp(Player));
	Entry.bLeaving = false;
	for (const EPDStationPhase Phase : {EPDStationPhase::StationOpen, EPDStationPhase::ReturningToStation, EPDStationPhase::Settlement})
	{
		Snapshot.Phase = Phase;
		TestTrue(TEXT("대기·귀환·정산은 캠프 문맥"), Camp->IsPlayerInCamp(Player));
	}
	for (const EPDStationPhase Phase : {EPDStationPhase::Starting, EPDStationPhase::TravellingToRaid, EPDStationPhase::RaidActive, EPDStationPhase::Closing})
	{
		Snapshot.Phase = Phase;
		TestFalse(TEXT("출격 승인·이동·레이드·종료는 캠프 시험 문맥 아님"), Camp->IsPlayerInCamp(Player));
	}
	Snapshot.Phase = EPDStationPhase::StationOpen;
	FWorldContext* OtherContext = nullptr;
	UWorld* OtherWorld = PDTestWorldUtils::CreateTestWorld(OtherContext);
	if (TestNotNull(TEXT("별도 월드"), OtherWorld))
	{
		APlayerState* OtherPlayer = OtherWorld->SpawnActor<APlayerState>();
		Entry.PlayerState = OtherPlayer;
		TestFalse(TEXT("다른 월드 참가자를 잘못 등록해도 거절"), Camp->IsPlayerInCamp(OtherPlayer));
		Entry.PlayerState = Player;
		PDTestWorldUtils::DestroyTestWorld(OtherWorld);
	}
	World->bIsTearingDown = true;
	TestFalse(TEXT("종료 중 월드에서는 캠프 시험을 다시 켜지 않음"), Camp->IsPlayerInCamp(Player));
	World->bIsTearingDown = false;
	World->SetGameState(World->SpawnActor<APDRaidGameState>());
	TestFalse(TEXT("레이드에서 남은 이전 캠프 참조는 거절"), Camp->IsPlayerInCamp(Player));
	World->SetGameState(nullptr);
	TestFalse(TEXT("현재 GameState가 없으면 이전 캠프 상태를 사용하지 않음"), Camp->IsPlayerInCamp(Player));
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
