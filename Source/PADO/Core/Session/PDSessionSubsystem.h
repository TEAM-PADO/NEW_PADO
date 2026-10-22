#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/Session/Struct/PDSessionEntry.h"
#include "Core/Session/Struct/PDSessionSettings.h"
#include "Core/Session/Struct/PDSessionOperationResult.h"
#include "PDSessionSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDSessionOperationComplete, bool, bSuccess, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDSessionJoinComplete, bool, bSuccess, const FString&, ConnectString);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPDSessionSearchComplete, bool, bSuccess, const TArray<FPDSessionEntry>&, Sessions);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDSessionOperationCompleted, const FPDSessionOperationResult&, Result);

/**
 * PADO의 비동기 OnlineSubsystem 세션 작업을 담당합니다.
 *
 * 이 서브시스템은 맵 이동이나 정거장·레이드 규칙을 승인하지 않습니다.
 * UPDGameFlowSubsystem과 서버 GameMode가 완료 이벤트를 받아 다음 흐름을 처리합니다.
 */
UCLASS()
class PADO_API UPDSessionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 광고되는 PADO Listen Server 세션을 생성합니다. 비밀번호 원문은 OSS 세션 설정에 저장하지 않습니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Session")
	void CreateSession(const FPDSessionSettings& Settings, const FString& Password = FString());

	/** 지정한 제품 식별자의 공개방과 비밀번호방을 모두 검색합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Session")
	void FindSessions(const FString& ProductId, int32 MaxResults = 50);

	/** OnFindComplete에서 받은 세션 항목 중 하나에 참가합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Session")
	void JoinSession(const FBlueprintSessionResult& SessionResult);

	/** 로컬 게임 세션을 파기합니다. 정상 이탈은 서버 승인·최종 저장 요청 후 호출하며 파일 완료를 기다리지 않습니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Session")
	void DestroySession();

	UFUNCTION(BlueprintPure, Category = "PADO|Session")
	bool IsOperationInProgress() const;
	/** @brief 코드형 결과의 현재 요청 ID입니다. 즉시 거절은 진행 중 요청 ID를 바꾸지 않습니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Session")
	FGuid GetActiveRequestId() const { return ActiveRequestId; }
	/** @brief 늦게 연결한 UI가 마지막 OSS 결과를 조회합니다. 캠프 입장 완료 결과는 아닙니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Session")
	FPDSessionOperationResult GetLastOperationResult() const { return LastOperationResult; }
	/** @brief 기존 완료 Delegate와 같은 결과를 코드·요청 ID와 함께 제공합니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Session")
	FPDSessionOperationCompleted OnOperationCompleteDetailed;

	UFUNCTION(BlueprintPure, Category = "PADO|Session")
	/** 서버 게임 월드의 실제 접속 인원으로 검사합니다. Steam 로비 잔여 좌석은 사용하지 않습니다. */
	bool IsCurrentSessionFull() const;
	/** 호스트를 포함한 방 정원입니다. 활성 세션이 없으면 0입니다. */
	int32 GetCurrentSessionMaxPlayers() const;
	/** 이미 생성된 접속 Controller를 셉니다. 맵 로딩 중인 플레이어도 정원을 차지합니다. */
	static int32 CountGamePlayers(const UWorld* World);

	UFUNCTION(BlueprintPure, Category = "PADO|Session")
	bool HasActiveSession() const;

	/** 현재 호스트 세션이 비밀번호 검증을 요구하는지 반환합니다. */
	bool IsActiveSessionPasswordProtected() const;

	/** 호스트 런타임에 보관한 검증값으로 비밀번호를 확인합니다. */
	bool VerifyActiveSessionPassword(const FString& Password) const;

	/** 맵 왕복에도 유지되는 세션 단위 비밀번호 실패 제한을 적용합니다. 서버 PreLogin에서 호출합니다. */
	bool ValidateActiveSessionPassword(const FString& SteamId, const FString& Password, FString& OutError);

	UPROPERTY(BlueprintAssignable, Category = "PADO|Session")
	FPDSessionOperationComplete OnCreateComplete;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Session")
	FPDSessionJoinComplete OnJoinComplete;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Session")
	FPDSessionOperationComplete OnDestroyComplete;

	UPROPERTY(BlueprintAssignable, Category = "PADO|Session")
	FPDSessionSearchComplete OnFindComplete;

private:
	friend class FPDSessionFailureCodeTest;
	/** @brief 기존 OSS 단일 작업 수명을 사용하며 새 작업 관리자나 네트워크 요청은 만들지 않습니다. */
	FGuid ActiveRequestId;
	UPROPERTY(Transient)
	FPDSessionOperationResult LastOperationResult;
	/** @brief 결과를 값 사본으로 발행한 후 기존 Delegate도 그대로 호출합니다. */
	void PublishOperationResult(EPDSessionOperation RequestOperation, EPDSessionResultCode Code, const FString& Error = FString(),
		const FString& ConnectString = FString(), const TArray<FPDSessionEntry>& Sessions = {}, bool bRejectedRequest = false);
	/** @brief 기존 세션 정리 후에도 최초 참가 요청 ID를 유지하여 실제 참가를 시작합니다. */
	void BeginJoin();
	friend class FPDSessionCapacityTest;
	friend class FPDSessionSearchPopulationTest;
	friend class FPDSessionExternalJoinTest;
	friend class FPDSessionInvisibleLobbyTest;
	/** bHosting 대신 OSS가 제공한 로컬 사용자 ID와 세션 소유자 ID의 일치 여부로 호스트를 판정합니다. */
	bool IsLocalSessionHost(const FNamedOnlineSession* Session) const;
	/** Steam 호스트의 유효한 게임 로비만 대상으로 하며 NULL·LAN·참가자는 제외합니다. */
	uint64 GetInvisibleLobbyTarget(const FNamedOnlineSession* Session) const;
	/** 실제 로비 소유권을 확인한 뒤 Invisible 적용과 참가용 Presence 키 제거를 수행합니다. 인증은 초기화하지 않습니다. */
	bool ApplyInvisibleLobby(const FNamedOnlineSession* Session, const TCHAR* Reason);
	/** 실패한 동일 로비만 기존 세션 갱신 주기로 재시도하며 파기·다른 방 전환 시 취소합니다. */
	void RetryInvisibleLobby(const FNamedOnlineSession* Session);
	FName SessionProvider;
	uint64 PendingInvisibleLobbyId = 0;
	double NextInvisibleRetryTime = 0.0;
#if WITH_DEV_AUTOMATION_TESTS
	/** 실제 Steam 계정·로비 변경 없이 SDK 접수 성공·실패를 재현합니다. */
	TFunction<bool(uint64)> AutomationSetInvisibleLobby;
#endif
	/** 검색 가능한 로비·Presence는 유지하고 외부 초대·친구 참가 허용만 해제합니다. */
	static FOnlineSessionSettings BuildOnlineSettings(const FPDSessionSettings& Settings);
	/** 실행 중 수락과 Steam 실행 인자에서 전달된 외부 참가를 무시하며 기존 작업·참가 후보를 바꾸지 않습니다. */
	void HandleExternalInviteAccepted(bool bSuccess, int32 LocalUserNum, FUniqueNetIdPtr UserId,
		const FOnlineSessionSearchResult& InviteResult);
	/** 새 광고 키가 없는 기존 방은 OSS의 이전 인원 계산을 유지합니다. */
	static void ReadSearchPopulation(const FOnlineSession& Session, int32& OutCurrent, int32& OutMaximum);
	/** 호스트만 실제 인원을 광고하며 이동 중 일시적인 0명은 내보내지 않습니다. */
	bool RefreshAdvertisedPopulation(float DeltaSeconds);
	/** 월드에서 센 인원을 기존 OSS에 광고합니다. 호스트 판정·중복·실패 재시도 검사는 이 경로에 모읍니다. */
	void UpdateAdvertisedPopulation(const FNamedOnlineSession* Session, int32 PlayerCount);
	void HandlePopulationUpdateComplete(FName SessionName, bool bSuccess);
	FTSTicker::FDelegateHandle PopulationTicker;
	FDelegateHandle PopulationUpdateHandle;
	int32 PublishedPopulation = INDEX_NONE;
	int32 UpdatingPopulation = INDEX_NONE;
	FString UpdatingSessionId;
	bool bPopulationUpdateInFlight = false;
	double NextPopulationRetryTime = 0.0;

	struct FPasswordAttemptState
	{
		int32 FailureCount = 0;
		FDateTime RetryAllowedAt;
	};
	TMap<FString, FPasswordAttemptState> PasswordAttemptsBySteamId;

	enum class EOperation : uint8
	{
		None,
		Creating,
		Joining,
		Destroying,
		Finding
	};

	IOnlineSessionPtr SessionInterface;
	/** 세션 인터페이스와 같은 OSS의 계정 정보를 사용하며 사용자 ID를 문자열로 비교하지 않습니다. */
	IOnlineIdentityPtr IdentityInterface;
	TSharedPtr<FOnlineSessionSearch> ActiveSearch;
	FPDSessionSettings PendingCreateSettings;
	FBlueprintSessionResult PendingJoinResult;
	FString PendingSearchProductId;
	FString ActivePasswordSalt;
	FString ActivePasswordVerifier;
	FString PendingPasswordSalt;
	FString PendingPasswordVerifier;
	bool bCreateAfterDestroy = false;
	bool bJoinAfterDestroy = false;
	bool bActiveSessionPasswordProtected = false;
	bool bPendingSessionPasswordProtected = false;
	EOperation Operation = EOperation::None;
	FDelegateHandle CreateHandle;
	FDelegateHandle JoinHandle;
	FDelegateHandle DestroyHandle;
	FDelegateHandle FindHandle;
	FDelegateHandle ExternalInviteHandle;

	void BeginCreate(const FPDSessionSettings& Settings);
	void ConfigurePendingSessionAccess(const FPDSessionSettings& Settings, const FString& Password);
	void ClearActiveSessionAccess();
	void ClearPendingSessionAccess();
	void FailCreate(const FString& Error, EPDSessionResultCode Code = EPDSessionResultCode::CreateFailed, bool bRejectedRequest = false);
	void FailJoin(const FString& Error, EPDSessionResultCode Code = EPDSessionResultCode::JoinFailed, bool bRejectedRequest = false);
	ULocalPlayer* GetLocalPlayer() const;
	void HandleCreateComplete(FName SessionName, bool bSuccess);
	void HandleJoinComplete(FName SessionName, EOnJoinSessionCompleteResult::Type Result);
	void HandleDestroyComplete(FName SessionName, bool bSuccess);
	void HandleFindComplete(bool bSuccess);
};
