#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/Session/PDSessionSubsystem.h"
#include "Core/Station/PDStationGameMode.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "OnlineSessionSettings.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSessionCapacityTest, "PADO.Core.Session.GameCapacity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** Steam 로비에 이미 들어온 마지막 참가자를 거절하지 않고 실제 접속 생성 순서로 정원을 검사합니다. */
bool FPDSessionCapacityTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("정원 시험 월드"), World))
	{
		return false;
	}
	APDStationGameMode* Mode = World->SpawnActor<APDStationGameMode>();
	TArray<APlayerController*> Players;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		APlayerController* Player = World->SpawnActor<APlayerController>();
		if (Player)
		{
			/** 초기화하지 않은 시험 월드이므로 실제 엔진의 Controller 등록만 명시적으로 재현합니다. */
			World->AddController(Player);
			Players.Add(Player);
		}
	}
	if (TestNotNull(TEXT("정거장 규칙"), Mode) && TestEqual(TEXT("호스트 포함 실제 참가자 세 명"), Players.Num(), 3))
	{
		FString Error;
		TestEqual(TEXT("아직 PlayerState가 없어도 로딩 참가자를 셈"), UPDSessionSubsystem::CountGamePlayers(World), 3);
		TestTrue(TEXT("4인 방의 네 번째 PreLogin 허용"), Mode->ValidatePlayerCapacity(4, Error));
		TestTrue(TEXT("다른 참가자의 사전 승인도 별도 좌석을 만들지 않음"), Mode->ValidatePlayerCapacity(4, Error));
		TestTrue(TEXT("생성 전 실패는 자리를 점유하지 않음"), Mode->ValidatePlayerCapacity(4, Error));
		APlayerController* Fourth = World->SpawnActor<APlayerController>();
		if (TestNotNull(TEXT("네 번째 실제 접속 Controller"), Fourth))
		{
			World->AddController(Fourth);
			Players.Add(Fourth);
			TestEqual(TEXT("아직 PostLogin 전이어도 네 번째 접속은 정원을 차지"), UPDSessionSubsystem::CountGamePlayers(World), 4);
			TestFalse(TEXT("앞서 사전 승인된 다섯 번째도 Login 재검사에서 거절"), Mode->ValidatePlayerCapacity(4, Error));
			TestEqual(TEXT("만원 사유"), Error, FString(TEXT("The session is full.")));
			World->RemoveController(Fourth);
			TestTrue(TEXT("접속 실패·종료 정리 뒤 한 자리 복구"), Mode->ValidatePlayerCapacity(4, Error));
			TestTrue(TEXT("성공한 재검사는 이전 거절 사유 제거"), Error.IsEmpty());
		}
		TestFalse(TEXT("정원이 세 명인 방은 세 명에서 거절"), Mode->ValidatePlayerCapacity(3, Error));
		TestFalse(TEXT("활성 정원이 없으면 입장 거절"), Mode->ValidatePlayerCapacity(0, Error));
		TestFalse(TEXT("초기화 전 정거장 입장 요청 거절"), Mode->ValidatePlayerAdmission(Error));
		APlayerController* Rejected = Mode->Login(nullptr, ROLE_AutonomousProxy, FString(), FString(), FUniqueNetIdRepl(), Error);
		TestNull(TEXT("Login도 정거장 검사를 우회하지 않음"), Rejected);
	}
	for (APlayerController* Player : Players)
	{
		World->RemoveController(Player);
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSessionSearchPopulationTest, "PADO.Core.Session.SearchPopulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** Steam 좌석과 게임 인원이 다른 경우, 예전 방 호환, 잘못된 광고값을 같은 검색 경로로 검증합니다. */
bool FPDSessionSearchPopulationTest::RunTest(const FString& Parameters)
{
	FOnlineSession Session;
	Session.SessionSettings.NumPublicConnections = 4;
	Session.NumOpenPublicConnections = 0;
	const FName PopulationKey(TEXT("PADO_GamePlayers"));
	Session.SessionSettings.Set(PopulationKey, 3, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	int32 Current = INDEX_NONE;
	int32 Maximum = INDEX_NONE;
	UPDSessionSubsystem::ReadSearchPopulation(Session, Current, Maximum);
	TestEqual(TEXT("로비 잔여 0이어도 실제 게임 인원 광고 3명 표시"), Current, 3);
	TestEqual(TEXT("정원은 호스트 포함 네 명"), Maximum, 4);
	Session.NumOpenPublicConnections = 3;
	UPDSessionSubsystem::ReadSearchPopulation(Session, Current, Maximum);
	TestEqual(TEXT("기존 OSS 광고가 1/4로 남아 있어도 게임 광고 3/4 우선"), Current, 3);
	Session.SessionSettings.Set(PopulationKey, 4, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	UPDSessionSubsystem::ReadSearchPopulation(Session, Current, Maximum);
	TestEqual(TEXT("네 번째 입장 완료 후 4/4 표시"), Current, 4);
	Session.SessionSettings.Set(PopulationKey, 2, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	UPDSessionSubsystem::ReadSearchPopulation(Session, Current, Maximum);
	TestEqual(TEXT("이탈 후 변경된 광고 인원 표시"), Current, 2);
	Session.SessionSettings.Remove(PopulationKey);
	Session.NumOpenPublicConnections = 1;
	UPDSessionSubsystem::ReadSearchPopulation(Session, Current, Maximum);
	TestEqual(TEXT("새 광고 키 없는 기존 방의 3/4 호환"), Current, 3);
	Session.SessionSettings.Set(PopulationKey, 9, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	UPDSessionSubsystem::ReadSearchPopulation(Session, Current, Maximum);
	TestEqual(TEXT("정원 초과 광고는 기존 계산으로 대체"), Current, 3);
	Session.SessionSettings.Set(PopulationKey, -1, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	UPDSessionSubsystem::ReadSearchPopulation(Session, Current, Maximum);
	TestEqual(TEXT("음수 광고를 인원으로 표시하지 않음"), Current, 3);
	Session.SessionSettings.NumPublicConnections = 0;
	UPDSessionSubsystem::ReadSearchPopulation(Session, Current, Maximum);
	TestEqual(TEXT("잘못된 정원에서 음수 인원 방지"), Current, 0);
	return true;
}

#endif
