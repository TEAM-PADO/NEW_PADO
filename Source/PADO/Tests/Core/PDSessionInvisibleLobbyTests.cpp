#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/Session/PDSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "OnlineSessionSettings.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemTypes.h"
#include "UObject/StrongObjectPtr.h"

namespace PDInvisibleLobbyTest
{
	/** 테스트 전용 로비 ID입니다. SDK나 실제 Steam 계정으로 접속하지 않습니다. */
	class FLobbyInfo final : public FOnlineSessionInfo
	{
	public:
		explicit FLobbyInfo(const FString& Value) : Id(FUniqueNetIdString::Create(Value, FName(TEXT("STEAM"))))
		{
		}
		virtual const FUniqueNetId& GetSessionId() const override
		{
			return *Id;
		}
		virtual const uint8* GetBytes() const override
		{
			return Id->GetBytes();
		}
		virtual int32 GetSize() const override
		{
			return Id->GetSize();
		}
		virtual bool IsValid() const override
		{
			return Id->IsValid();
		}
		virtual FString ToString() const override
		{
			return Id->ToString();
		}
		virtual FString ToDebugString() const override
		{
			return Id->ToDebugString();
		}
	private:
		FUniqueNetIdStringRef Id;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSessionInvisibleLobbyTest, "PADO.Core.Session.InvisibleLobbyLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 독립 NULL 세션 저장소와 SDK 접수 대역으로 생성·갱신·실패 재시도·이전 방 차단을 검증합니다. */
bool FPDSessionInvisibleLobbyTest::RunTest(const FString& Parameters)
{
	const FName ProviderInstance(*FString::Printf(TEXT("NULL:PDInvisible_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	IOnlineSubsystem* Online = IOnlineSubsystem::Get(ProviderInstance);
	if (!TestNotNull(TEXT("실제 참가자와 분리된 NULL 시험 인스턴스"), Online))
	{
		return false;
	}
	IOnlineSessionPtr Sessions = Online->GetSessionInterface();
	if (!TestTrue(TEXT("독립 세션 저장소"), Sessions.IsValid()))
	{
		IOnlineSubsystem::Destroy(ProviderInstance);
		return false;
	}
	TStrongObjectPtr<UGameInstance> Instance(NewObject<UGameInstance>());
	TStrongObjectPtr<UPDSessionSubsystem> Subsystem(NewObject<UPDSessionSubsystem>(Instance.Get()));
	Subsystem->SessionInterface = Sessions;
	Subsystem->SessionProvider = FName(TEXT("STEAM"));
	int32 Calls = 0;
	bool bSDKSuccess = true;
	uint64 LastLobby = 0;
	Subsystem->AutomationSetInvisibleLobby = [&](uint64 LobbyId)
	{
		++Calls;
		LastLobby = LobbyId;
		return bSDKSuccess;
	};
	FPDSessionSettings Settings;
	Settings.RoomName = TEXT("Invisible 공개방 검색 유지");
	TestTrue(TEXT("공개 OSS 생성 API로 독립 시험 세션 준비"),
		Sessions->CreateSession(0, NAME_GameSession, UPDSessionSubsystem::BuildOnlineSettings(Settings)));
	FNamedOnlineSession* Session = Sessions->GetNamedSession(NAME_GameSession);
	if (!TestNotNull(TEXT("호스트 시험 세션"), Session))
	{
		Subsystem->SessionInterface.Reset();
		Sessions.Reset();
		IOnlineSubsystem::Destroy(ProviderInstance);
		return false;
	}
	Session->bHosting = true;
	Session->SessionState = EOnlineSessionState::Pending;
	const FString LobbyId(TEXT("109775242112233445"));
	const uint64 ExpectedLobby = 109775242112233445ULL;
	Session->SessionInfo = MakeShared<PDInvisibleLobbyTest::FLobbyInfo>(LobbyId);
	TestEqual(TEXT("Steam 호스트의 게임 로비만 대상"), UPDSessionSubsystem::GetInvisibleLobbyTarget(FName(TEXT("STEAM")), Session), ExpectedLobby);
	TestEqual(TEXT("NULL은 변경 대상 아님"), UPDSessionSubsystem::GetInvisibleLobbyTarget(FName(TEXT("NULL")), Session), uint64(0));
	TestEqual(TEXT("파기된 방은 변경 대상 아님"), UPDSessionSubsystem::GetInvisibleLobbyTarget(FName(TEXT("STEAM")), nullptr), uint64(0));
	Session->bHosting = false;
	TestFalse(TEXT("참가자는 SDK 변경 요청을 보내지 않음"), Subsystem->ApplyInvisibleLobby(Session, TEXT("ClientTest")));
	Session->bHosting = true;
	Session->SessionSettings.bIsLANMatch = true;
	TestFalse(TEXT("LAN은 변경하지 않음"), Subsystem->ApplyInvisibleLobby(Session, TEXT("LANTest")));
	Session->SessionSettings.bIsLANMatch = false;
	Session->SessionSettings.bUseLobbiesIfAvailable = false;
	TestFalse(TEXT("로비가 아닌 서버 세션은 변경하지 않음"), Subsystem->ApplyInvisibleLobby(Session, TEXT("ServerTest")));
	Session->SessionSettings.bUseLobbiesIfAvailable = true;
	TestEqual(TEXT("제외 대상에는 SDK 호출 없음"), Calls, 0);
	for (const TCHAR* Invalid : { TEXT(""), TEXT("123invalid"), TEXT("-1"), TEXT("123.5"), TEXT("18446744073709551616") })
	{
		Session->SessionInfo = MakeShared<PDInvisibleLobbyTest::FLobbyInfo>(Invalid);
		TestFalse(TEXT("잘못된 로비 ID 거절"), Subsystem->ApplyInvisibleLobby(Session, TEXT("InvalidIdTest")));
	}
	Session->SessionInfo = MakeShared<PDInvisibleLobbyTest::FLobbyInfo>(LobbyId);
	Subsystem->Operation = UPDSessionSubsystem::EOperation::Creating;
	Subsystem->HandleCreateComplete(FName(TEXT("OtherSession")), true);
	TestEqual(TEXT("다른 세션 생성 완료는 무시"), Calls, 0);
	Subsystem->HandleCreateComplete(NAME_GameSession, true);
	TestEqual(TEXT("생성 완료에서 Invisible 적용"), Calls, 1);
	TestEqual(TEXT("생성한 동일 로비에 적용"), LastLobby, ExpectedLobby);
	Subsystem->HandleCreateComplete(NAME_GameSession, true);
	TestEqual(TEXT("끝난 생성의 중복·늦은 완료 무시"), Calls, 1);
	TestTrue(TEXT("검색 광고 유지"), Session->SessionSettings.bShouldAdvertise);
	TestTrue(TEXT("로비·Presence 유지"), Session->SessionSettings.bUsesPresence && Session->SessionSettings.bUseLobbiesIfAvailable);
	TestFalse(TEXT("외부 초대·친구 참가 허용은 계속 해제"), Session->SessionSettings.bAllowInvites || Session->SessionSettings.bAllowJoinViaPresence);
	Subsystem->UpdatingSessionId = LobbyId;
	Subsystem->UpdatingPopulation = 2;
	Subsystem->bPopulationUpdateInFlight = true;
	Subsystem->HandlePopulationUpdateComplete(NAME_GameSession, true);
	TestEqual(TEXT("인원 갱신 성공 후 재적용"), Calls, 2);
	TestEqual(TEXT("실제 인원 광고 성공도 기존대로 반영"), Subsystem->PublishedPopulation, 2);
	Subsystem->bPopulationUpdateInFlight = true;
	Subsystem->HandlePopulationUpdateComplete(NAME_GameSession, false);
	TestEqual(TEXT("갱신 일부 실패로 Public이 남을 가능성도 복구"), Calls, 3);
	Subsystem->UpdatingSessionId = TEXT("109775242112233446");
	Subsystem->bPopulationUpdateInFlight = true;
	Subsystem->HandlePopulationUpdateComplete(NAME_GameSession, true);
	TestEqual(TEXT("다른 방의 이전 갱신 결과 무시"), Calls, 3);
	bSDKSuccess = false;
	TestFalse(TEXT("SDK 적용 실패 기록"), Subsystem->ApplyInvisibleLobby(Session, TEXT("FailureTest")));
	TestEqual(TEXT("동일 로비만 재시도 대상으로 보관"), Subsystem->PendingInvisibleLobbyId, ExpectedLobby);
	const int32 BeforeRetry = Calls;
	Subsystem->RetryInvisibleLobby(Session);
	TestEqual(TEXT("5초 대기 전 재요청 없음"), Calls, BeforeRetry);
	Subsystem->NextInvisibleRetryTime = 0.0;
	Subsystem->bPopulationUpdateInFlight = true;
	Subsystem->RetryInvisibleLobby(Session);
	TestEqual(TEXT("OSS 인원 갱신 중 SDK 재시도 보류"), Calls, BeforeRetry);
	Subsystem->bPopulationUpdateInFlight = false;
	Subsystem->Operation = UPDSessionSubsystem::EOperation::Destroying;
	Subsystem->RetryInvisibleLobby(Session);
	TestEqual(TEXT("세션 파기 중 SDK 호출 없음"), Calls, BeforeRetry);
	Subsystem->Operation = UPDSessionSubsystem::EOperation::None;
	bSDKSuccess = true;
	Subsystem->RetryInvisibleLobby(Session);
	TestEqual(TEXT("대기 뒤 같은 로비 재시도"), Calls, BeforeRetry + 1);
	TestEqual(TEXT("성공 후 재시도 상태 해제"), Subsystem->PendingInvisibleLobbyId, uint64(0));
	bSDKSuccess = false;
	Subsystem->ApplyInvisibleLobby(Session, TEXT("OldLobbyTest"));
	Session->SessionInfo = MakeShared<PDInvisibleLobbyTest::FLobbyInfo>(TEXT("109775242112233446"));
	const int32 BeforeNewLobby = Calls;
	Subsystem->NextInvisibleRetryTime = 0.0;
	Subsystem->RetryInvisibleLobby(Session);
	TestEqual(TEXT("이전 로비 재시도를 새 로비에 적용하지 않음"), Calls, BeforeNewLobby);
	TestEqual(TEXT("새 로비 발견 시 이전 재시도 취소"), Subsystem->PendingInvisibleLobbyId, uint64(0));
	Subsystem->ApplyInvisibleLobby(Session, TEXT("CloseTest"));
	Subsystem->RetryInvisibleLobby(nullptr);
	TestEqual(TEXT("사라진 세션은 재시도 취소"), Subsystem->PendingInvisibleLobbyId, uint64(0));
	Subsystem->ApplyInvisibleLobby(Session, TEXT("CleanupTest"));
	Subsystem->ClearActiveSessionAccess();
	TestEqual(TEXT("일반 세션 정리도 재시도 ID 제거"), Subsystem->PendingInvisibleLobbyId, uint64(0));
	TestEqual(TEXT("일반 세션 정리도 예약 시각 제거"), Subsystem->NextInvisibleRetryTime, 0.0);
	Sessions->RemoveNamedSession(NAME_GameSession);
	Subsystem->SessionInterface.Reset();
	/** NULL 인스턴스 종료 전에 시험에서 빌린 인터페이스 참조를 모두 반환합니다. */
	Sessions.Reset();
	IOnlineSubsystem::Destroy(ProviderInstance);
	return true;
}

#endif
