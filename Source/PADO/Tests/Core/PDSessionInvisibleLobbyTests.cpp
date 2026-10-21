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
	Subsystem->IdentityInterface = Online->GetIdentityInterface();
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
		Subsystem->IdentityInterface.Reset();
		Sessions.Reset();
		IOnlineSubsystem::Destroy(ProviderInstance);
		return false;
	}
	/** Steam OSS가 bHosting을 설정하지 않는 실제 호스트 조건을 재현합니다. */
	Session->bHosting = false;
	Session->SessionState = EOnlineSessionState::Pending;
	const FUniqueNetIdPtr OwnerId = Session->OwningUserId;
	if (!TestTrue(TEXT("시험용 로컬 사용자와 소유자 ID 준비"), Subsystem->IdentityInterface.IsValid()
		&& OwnerId.IsValid() && OwnerId->IsValid()))
	{
		Sessions->RemoveNamedSession(NAME_GameSession);
		Subsystem->SessionInterface.Reset();
		Subsystem->IdentityInterface.Reset();
		Sessions.Reset();
		IOnlineSubsystem::Destroy(ProviderInstance);
		return false;
	}
	const FString LobbyId(TEXT("109775242112233445"));
	const uint64 ExpectedLobby = 109775242112233445ULL;
	Session->SessionInfo = MakeShared<PDInvisibleLobbyTest::FLobbyInfo>(LobbyId);
	TestTrue(TEXT("bHosting이 false여도 로컬 ID와 소유자 ID가 같으면 호스트"), Subsystem->IsLocalSessionHost(Session));
	TestEqual(TEXT("bHosting이 false인 Steam 호스트의 게임 로비 대상"), Subsystem->GetInvisibleLobbyTarget(Session), ExpectedLobby);
	Subsystem->SessionProvider = FName(TEXT("NULL"));
	TestTrue(TEXT("NULL도 실제 소유자는 동일한 ID 기준으로 판정"), Subsystem->IsLocalSessionHost(Session));
	TestEqual(TEXT("NULL은 SDK 변경 대상 아님"), Subsystem->GetInvisibleLobbyTarget(Session), uint64(0));
	Subsystem->SessionProvider = FName(TEXT("STEAM"));
	TestEqual(TEXT("파기된 방은 변경 대상 아님"), Subsystem->GetInvisibleLobbyTarget(nullptr), uint64(0));
	Session->OwningUserId = FUniqueNetIdString::Create(TEXT("OtherOwner"), OwnerId->GetType());
	Session->LocalOwnerId = OwnerId;
	Session->bHosting = true;
	TestFalse(TEXT("bHosting이 true여도 다른 소유자면 참가자이며 LocalOwnerId로 오인하지 않음"), Subsystem->IsLocalSessionHost(Session));
	TestFalse(TEXT("참가자는 SDK 변경 요청을 보내지 않음"), Subsystem->ApplyInvisibleLobby(Session, TEXT("ClientTest")));
	Session->OwningUserId = FUniqueNetIdString::Create(OwnerId->ToString(), FName(TEXT("OtherProvider")));
	TestFalse(TEXT("ID 문자열이 같아도 공급자 타입이 다르면 거절"), Subsystem->IsLocalSessionHost(Session));
	Session->OwningUserId.Reset();
	TestFalse(TEXT("세션 소유자 누락은 호스트로 간주하지 않음"), Subsystem->ApplyInvisibleLobby(Session, TEXT("MissingOwnerTest")));
	Session->OwningUserId = OwnerId;
	Session->HostingPlayerNum = INDEX_NONE;
	TestFalse(TEXT("초기화 전 로컬 사용자 번호 거절"), Subsystem->IsLocalSessionHost(Session));
	Session->HostingPlayerNum = MAX_LOCAL_PLAYERS;
	TestFalse(TEXT("범위 밖 로컬 사용자 번호 거절"), Subsystem->IsLocalSessionHost(Session));
	Session->HostingPlayerNum = 1;
	TestFalse(TEXT("번호만 있고 로컬 계정 ID가 없으면 거절"), Subsystem->IsLocalSessionHost(Session));
	Session->HostingPlayerNum = 0;
	Subsystem->IdentityInterface.Reset();
	TestFalse(TEXT("Identity 인터페이스 누락은 bHosting으로 우회하지 않음"), Subsystem->IsLocalSessionHost(Session));
	Subsystem->IdentityInterface = Online->GetIdentityInterface();
	Session->bHosting = false;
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

	/** 인원 갱신도 대역 함수가 아니라 독립 OSS의 실제 UpdateSession과 완료 Delegate를 통과시킵니다. */
	bSDKSuccess = true;
	int32 AdvertisementUpdates = 0;
	FDelegateHandle PopulationHandle = Sessions->AddOnUpdateSessionCompleteDelegate_Handle(
		FOnUpdateSessionCompleteDelegate::CreateUObject(Subsystem.Get(), &UPDSessionSubsystem::HandlePopulationUpdateComplete));
	FDelegateHandle ObserveHandle = Sessions->AddOnUpdateSessionCompleteDelegate_Handle(
		FOnUpdateSessionCompleteDelegate::CreateLambda([&](FName SessionName, bool bSuccess)
		{
			if (SessionName == NAME_GameSession)
			{
				++AdvertisementUpdates;
			}
		}));
	const int32 BeforePopulation = Calls;
	Subsystem->UpdateAdvertisedPopulation(Session, 3);
	int32 Advertised = 0;
	Session->SessionSettings.Get(FName(TEXT("PADO_GamePlayers")), Advertised);
	TestEqual(TEXT("bHosting false 호스트도 실제 OSS에 3명 광고"), Advertised, 3);
	TestEqual(TEXT("실제 완료 콜백이 광고 성공 인원을 기록"), Subsystem->PublishedPopulation, 3);
	TestEqual(TEXT("실제 인원 갱신 완료 뒤 Invisible 재적용"), Calls, BeforePopulation + 1);
	Subsystem->UpdateAdvertisedPopulation(Session, 3);
	Subsystem->UpdateAdvertisedPopulation(Session, 0);
	TestEqual(TEXT("같은 인원과 여행 중 0명은 중복 광고하지 않음"), AdvertisementUpdates, 1);
	Subsystem->UpdateAdvertisedPopulation(Session, 4);
	TestEqual(TEXT("네 번째 입장 시 4명 광고"), Subsystem->PublishedPopulation, 4);
	Subsystem->UpdateAdvertisedPopulation(Session, 2);
	TestEqual(TEXT("이탈 뒤 2명으로 광고 갱신"), Subsystem->PublishedPopulation, 2);
	Session->bHosting = true;
	Session->OwningUserId = FUniqueNetIdString::Create(TEXT("OtherOwner"), OwnerId->GetType());
	Subsystem->UpdateAdvertisedPopulation(Session, 1);
	TestEqual(TEXT("다른 세션 소유자는 bHosting true여도 광고를 바꾸지 않음"), AdvertisementUpdates, 3);
	Session->OwningUserId = OwnerId;
	Session->bHosting = false;
	Subsystem->bPopulationUpdateInFlight = true;
	Subsystem->UpdateAdvertisedPopulation(Session, 1);
	TestEqual(TEXT("기존 광고 요청 진행 중에는 추가 요청 없음"), AdvertisementUpdates, 3);
	Subsystem->bPopulationUpdateInFlight = false;
	Subsystem->NextPopulationRetryTime = FPlatformTime::Seconds() + 5.0;
	Subsystem->UpdateAdvertisedPopulation(Session, 1);
	TestEqual(TEXT("실패 재시도 대기 중에는 추가 광고 없음"), AdvertisementUpdates, 3);
	Subsystem->NextPopulationRetryTime = 0.0;
	Session->SessionState = EOnlineSessionState::Destroying;
	Subsystem->UpdateAdvertisedPopulation(Session, 1);
	TestEqual(TEXT("파기 중에는 광고하지 않음"), AdvertisementUpdates, 3);
	Session->SessionState = EOnlineSessionState::Pending;
	Subsystem->SessionProvider = FName(TEXT("NULL"));
	const int32 BeforeLocalAdvertisement = Calls;
	Subsystem->UpdateAdvertisedPopulation(Session, 1);
	TestEqual(TEXT("NULL 호스트도 실제 인원 광고는 유지"), Subsystem->PublishedPopulation, 1);
	TestEqual(TEXT("NULL 광고 갱신은 Steam SDK를 호출하지 않음"), Calls, BeforeLocalAdvertisement);
	Subsystem->SessionProvider = FName(TEXT("STEAM"));
	Session->SessionSettings.bIsLANMatch = true;
	Subsystem->UpdateAdvertisedPopulation(Session, 2);
	TestEqual(TEXT("LAN 호스트도 실제 인원 광고는 유지"), Subsystem->PublishedPopulation, 2);
	TestEqual(TEXT("LAN 광고 갱신은 Steam SDK를 호출하지 않음"), Calls, BeforeLocalAdvertisement);
	Sessions->ClearOnUpdateSessionCompleteDelegate_Handle(PopulationHandle);
	Sessions->ClearOnUpdateSessionCompleteDelegate_Handle(ObserveHandle);
	Sessions->RemoveNamedSession(NAME_GameSession);
	Subsystem->SessionInterface.Reset();
	Subsystem->IdentityInterface.Reset();
	/** NULL 인스턴스 종료 전에 시험에서 빌린 인터페이스 참조를 모두 반환합니다. */
	Sessions.Reset();
	IOnlineSubsystem::Destroy(ProviderInstance);
	return true;
}

#endif
