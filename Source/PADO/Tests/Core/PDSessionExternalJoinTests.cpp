#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/GameFlow/PDGameInstance.h"
#include "Core/Session/PDSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "OnlineSessionSettings.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSessionExternalJoinTest, "PADO.Core.Session.ExternalJoinDisabled",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 실제 생성 경로의 설정으로 두 방 유형의 목록 광고 유지와 외부 초대의 무동작을 확인합니다. */
bool FPDSessionExternalJoinTest::RunTest(const FString& Parameters)
{
	for (const EPDSessionVisibility Visibility : { EPDSessionVisibility::Public, EPDSessionVisibility::PasswordProtected })
	{
		FPDSessionSettings Settings;
		Settings.Visibility = Visibility;
		Settings.RoomName = TEXT("한글 방 이름 TestRoom");
		Settings.MaxConnections = 4;
		const FOnlineSessionSettings Online = UPDSessionSubsystem::BuildOnlineSettings(Settings);
		TestFalse(TEXT("공개방·비밀번호방 모두 초대 불허"), Online.bAllowInvites);
		TestFalse(TEXT("공개방·비밀번호방 모두 친구 Presence 참가 불허"), Online.bAllowJoinViaPresence);
		TestFalse(TEXT("친구 전용 참가 예외도 없음"), Online.bAllowJoinViaPresenceFriendsOnly);
		TestTrue(TEXT("게임 내 검색을 위한 광고 유지"), Online.bShouldAdvertise);
		TestTrue(TEXT("기존 로비 기반 Steam 참가 유지"), Online.bUseLobbiesIfAvailable);
		TestTrue(TEXT("기존 Presence 설정 유지"), Online.bUsesPresence);
		TestTrue(TEXT("캠프의 일반 참가 가능 설정 유지"), Online.bAllowJoinInProgress);
		TestFalse(TEXT("Steam 세션을 LAN으로 바꾸지 않음"), Online.bIsLANMatch);
		TestEqual(TEXT("호스트 포함 정원 유지"), Online.NumPublicConnections, 4);
		FString ProductId;
		int32 AccessType = INDEX_NONE;
		TestTrue(TEXT("제품 필터 키 유지"), Online.Get(FName(TEXT("PADO_ProductId")), ProductId));
		TestEqual(TEXT("기존 제품으로 검색 가능"), ProductId, Settings.ProductId);
		TestTrue(TEXT("비밀번호방 구분 메타데이터 유지"), Online.Get(FName(TEXT("PADO_AccessType")), AccessType));
		TestEqual(TEXT("접근 유형 유지"), AccessType, static_cast<int32>(Visibility));
	}
	FPDSessionSettings LAN;
	LAN.bIsLANMatch = true;
	LAN.bUseLobbiesIfAvailable = false;
	LAN.bAllowJoinInProgress = false;
	const FOnlineSessionSettings LANOnline = UPDSessionSubsystem::BuildOnlineSettings(LAN);
	TestTrue(TEXT("기존 로컬 검증용 LAN 설정 유지"), LANOnline.bIsLANMatch);
	TestFalse(TEXT("로컬 검증용 로비 미사용 유지"), LANOnline.bUseLobbiesIfAvailable);
	TestFalse(TEXT("기존 합류 마감 설정 유지"), LANOnline.bAllowJoinInProgress);

	TStrongObjectPtr<UGameInstance> Instance(NewObject<UGameInstance>());
	TStrongObjectPtr<UPDSessionSubsystem> Session(NewObject<UPDSessionSubsystem>(Instance.Get()));
	const TSharedPtr<FOnlineSessionSearch> Search = MakeShared<FOnlineSessionSearch>();
	Session->ActiveSearch = Search;
	Session->PendingSearchProductId = TEXT("검색 중인 제품");
	Session->PendingJoinResult.OnlineResult.Session.OwningUserName = TEXT("사용자가 선택한 방");
	Session->ActivePasswordVerifier = TEXT("호스트의 비밀번호 검증값");
	for (const UPDSessionSubsystem::EOperation Operation : { UPDSessionSubsystem::EOperation::None,
		UPDSessionSubsystem::EOperation::Creating, UPDSessionSubsystem::EOperation::Finding,
		UPDSessionSubsystem::EOperation::Joining, UPDSessionSubsystem::EOperation::Destroying })
	{
		Session->Operation = Operation;
		for (const bool bSuccess : { true, false })
		{
			Session->HandleExternalInviteAccepted(bSuccess, 0, nullptr, FOnlineSessionSearchResult());
			TestTrue(TEXT("외부 초대가 진행 중 작업·기존 세션을 정리하지 않음"), Session->Operation == Operation);
			TestTrue(TEXT("진행 중 목록 검색 보존"), Session->ActiveSearch == Search);
			TestEqual(TEXT("제품 검색 조건 보존"), Session->PendingSearchProductId, FString(TEXT("검색 중인 제품")));
			TestEqual(TEXT("목록에서 선택한 기존 참가 후보 보존"), Session->PendingJoinResult.OnlineResult.Session.OwningUserName,
				FString(TEXT("사용자가 선택한 방")));
			TestEqual(TEXT("호스트의 비밀번호 검증값 보존"), Session->ActivePasswordVerifier, FString(TEXT("호스트의 비밀번호 검증값")));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDExternalJoinCommandLineTest, "PADO.Core.Session.ExternalJoinCommandLine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 외부 참가 인자만 제거하고 시작 맵·인용부호·자동화 명령 등 다른 실행 옵션을 보존합니다. */
bool FPDExternalJoinCommandLineTest::RunTest(const FString& Parameters)
{
	const FString Normal = TEXT("/Game/PADO/Levels/L_MainMenu -log -ExecCmds=\"Automation RunTests PADO.Core\" -AUTH_LOGIN=Tester");
	TestEqual(TEXT("외부 요청 없는 정상 실행 인자는 원문 유지"), UPDGameInstance::RemoveExternalJoinArguments(*Normal), Normal);
	TestTrue(TEXT("빈 실행 인자 유지"), UPDGameInstance::RemoveExternalJoinArguments(TEXT("")).IsEmpty());
	TestTrue(TEXT("게임 종료 상태의 로비 초대는 자동 참가·잘못된 시작 맵으로 사용하지 않음"),
		UPDGameInstance::RemoveExternalJoinArguments(TEXT("+connect_lobby 109775242112233445")).IsEmpty());
	TestEqual(TEXT("게임 앞쪽 로비 초대 제거 후 정상 옵션 유지"),
		UPDGameInstance::RemoveExternalJoinArguments(*(TEXT("+connect_lobby 109775242112233445 ") + Normal)), Normal);
	TestEqual(TEXT("일반 서버 초대도 제거"), UPDGameInstance::RemoveExternalJoinArguments(TEXT("+connect 127.0.0.1:7777 -log")), FString(TEXT("-log")));
	TestEqual(TEXT("Steam이 넘긴 직접 연결 옵션도 제거"),
		UPDGameInstance::RemoveExternalJoinArguments(TEXT("-SteamConnectIP=127.0.0.1:7777 -log")), FString(TEXT("-log")));
	TestEqual(TEXT("대소문자와 여러 외부 참가 인자 처리"),
		UPDGameInstance::RemoveExternalJoinArguments(TEXT("+CONNECT_LOBBY=123 +CONNECT=127.0.0.1:7777 -SteamConnectIP 127.0.0.1:7777 -log")),
		FString(TEXT("-log")));
	TestEqual(TEXT("값이 빠져도 다음 정상 옵션은 제거하지 않음"),
		UPDGameInstance::RemoveExternalJoinArguments(TEXT("+connect_lobby -log")), FString(TEXT("-log")));
	TestEqual(TEXT("다음 외부 참가 옵션도 따로 제거"),
		UPDGameInstance::RemoveExternalJoinArguments(TEXT("+connect_lobby +connect 127.0.0.1:7777 -log")), FString(TEXT("-log")));
	const FString Quoted = TEXT("-ExecCmds=\"echo +connect_lobby 123\" -log");
	TestEqual(TEXT("다른 옵션의 인용 문자열 속 단어는 삭제하지 않음"),
		UPDGameInstance::RemoveExternalJoinArguments(*(TEXT("+connect_lobby 456 ") + Quoted)), Quoted);
	TestEqual(TEXT("공백이 있는 프로젝트 경로·인용부호 유지"),
		UPDGameInstance::RemoveExternalJoinArguments(TEXT("+connect_lobby 123 \"C:/Unreal Projects/PADO/PADO.uproject\" -log")),
		FString(TEXT("\"C:/Unreal Projects/PADO/PADO.uproject\" -log")));
	TestEqual(TEXT("중간 초대를 제거해도 앞의 인용 경로와 뒤 옵션이 붙지 않음"),
		UPDGameInstance::RemoveExternalJoinArguments(TEXT("\"C:/Unreal Projects/PADO/PADO.uproject\" +connect_lobby 123 -log")),
		FString(TEXT("\"C:/Unreal Projects/PADO/PADO.uproject\" -log")));
	TestEqual(TEXT("끝의 초대 제거 후 시작 맵 유지"),
		UPDGameInstance::RemoveExternalJoinArguments(TEXT("/Game/PADO/Levels/L_MainMenu +connect_lobby 123")),
		FString(TEXT("/Game/PADO/Levels/L_MainMenu")));
	return true;
}

#endif
