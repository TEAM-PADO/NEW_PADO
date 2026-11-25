// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "NPC/Service/Struct/PDServiceRequest.h"
#include "NPC/Service/Struct/PDServiceResult.h"
#include "NPC/Service/Struct/PDServiceSaveNotification.h"
#include "PDServiceRequestSubsystem.generated.h"

class APlayerController;
class IPDServiceTransport;
class UPDProfileSubsystem;
struct FPDProfileOperationResult;
struct FPDProfileSaveResult;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDServiceRequestComplete, const FPDServiceResult&, Result);
DECLARE_MULTICAST_DELEGATE(FPDServiceSaveStateChanged);
DECLARE_MULTICAST_DELEGATE_TwoParams(FPDServicePresentationComplete,const FPDServiceRequest&,const FPDServiceResult&);

/**
 * 로컬 플레이어의 NPC 서비스 요청 창구입니다(프로필 요청 `UPDProfileSubsystem`과 같은 방식).
 * RequestService는 Pending(요청 번호 1 이상), 호스트에서 즉시 완료된 실제 결과, 또는 접수 전 거절(요청 번호 0)을 반환하고, 접수한 요청은 같은 번호로
 * OnServiceRequestComplete를 한 번 통지합니다. 한 번에 한 요청만 보냅니다.
 * ResponseTimeout 안에 결과가 없으면 TimedOut으로 통지하고, RetryLastRequest로 같은 번호를 다시 보낼 수 있습니다.
 * 서버는 같은 번호를 한 번만 처리하므로 다시 보내도 차감·지급이 겹치지 않습니다.
 */
UCLASS()
class PADO_API UPDServiceRequestSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	/** Completed request context for local presentation only; emits no gameplay operation. */
	FPDServicePresentationComplete OnPresentationComplete;
	/** 결과를 기다리는 시간(초)입니다. 시험값입니다. */
	static constexpr float ResponseTimeout = 5.f;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;
	/** 선택 프로필의 현재 파일 상태를 읽습니다. 저장·거래 요청은 만들지 않습니다. */
	void RefreshProfileSaveStates();

	/** RequestId를 발급해 보냅니다. 원격 요청은 Pending, 호스트 동기 완료는 실제 결과를 반환합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Service")
	FPDServiceResult RequestService(const FPDServiceRequest& Request);

	/** 시간이 지나 끝난 마지막 요청을 같은 번호로 다시 보냅니다. 다시 보낼 요청이 없으면 InvalidRequest입니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Service")
	FPDServiceResult RetryLastRequest();

	/** 서버 결과를 받았습니다. 기다리던 요청(또는 시간이 지난 마지막 요청)의 번호가 아니면 무시하고 false를 반환합니다. */
	bool NotifyResult(const FPDServiceResult& Result);

	/** 그 플레이어 컨트롤러의 로컬 플레이어에 결과를 넘깁니다. 코어 전송 코드가 클라이언트에서 부릅니다. */
	static bool NotifyResultFor(const APlayerController* PlayerController, const FPDServiceResult& Result);

	UFUNCTION(BlueprintPure, Category = "PADO|Service")
	bool IsBusy() const;

	UFUNCTION(BlueprintPure, Category = "PADO|Service")
	bool CanRetry() const;
	const FPDServiceRequest* GetRetryRequest() const { return CanRetry() ? &RetryRequest : nullptr; }

	UPROPERTY(BlueprintAssignable, Category = "PADO|Service")
	FPDServiceRequestComplete OnServiceRequestComplete;

	/**
	 * 선택 프로필이 있으면 로컬 프로필 API를 다시 조회합니다. 서버의 왕복 알림으로 파일 상태를 덮어쓰지 않습니다.
	 * 프로필을 선택하지 않은 개발용 서비스 시험에서만 기존 알림을 사용합니다.
	 */
	bool NotifySaveState(const FPDServiceSaveNotification& Notification);

	/** 그 플레이어 컨트롤러의 로컬 플레이어에 저장 상태를 넘깁니다. */
	static bool NotifySaveStateFor(const APlayerController* PlayerController, const FPDServiceSaveNotification& Notification);

	/** 표시할 저장 상태가 있는지입니다. 코어가 저장을 연결하기 전(세션 전용)에는 없습니다. */
	bool HasSaveState() const { return LatestSave.Receipt.NpcRequestId > 0; }
	const FPDServiceSaveNotification& GetLatestSave() const { return LatestSave; }
	/** 저장 상태가 마지막으로 바뀐 시각(FPlatformTime::Seconds)입니다. 없으면 음수입니다. */
	double GetLatestSaveChangedAt() const { return LatestSaveChangedAt; }

	FPDServiceSaveStateChanged OnSaveStateChanged;

#if !UE_BUILD_SHIPPING
	/** 개발용 가짜 응답입니다(`PD.Service.Fake`). 켜면 전송 쪽 대신 이 내용으로 답합니다. bSilent면 답하지 않아 시간 초과를 확인합니다. */
	struct FFakeResponse
	{
		bool bEnabled = false;
		bool bSilent = false;
		EPDServiceResultCode Code = EPDServiceResultCode::Success;
		EPDServiceDelivery Delivery = EPDServiceDelivery::Inventory;
		EPDServiceSaveState SaveState = EPDServiceSaveState::Saved;
		float Delay = 0.3f;
	};
	static FFakeResponse FakeResponse;
#endif

private:
	struct FRequestContext
	{
		TWeakObjectPtr<APlayerController> Controller;
		TWeakObjectPtr<UWorld> World;
		FGuid SessionId;
		FGuid ProfileId;

		bool operator==(const FRequestContext&) const = default;
	};

	FRequestContext GetRequestContext() const;
	void ResetObsoleteRequest();
	void InvalidateRequest();
	void HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);
	void BindProfile();
	void SetDisplayedSave(const FPDServiceSaveNotification* Notification);
	UFUNCTION() void HandleProfileSaveStateChanged(const FPDServiceSaveNotification& Notification);
	UFUNCTION() void HandleProfileOperationComplete(const FPDProfileOperationResult& Result);
	UFUNCTION() void HandleProfileLoaded(bool bSuccess, const FString& Error);
	UFUNCTION() void HandleProfileSaved(const FPDProfileSaveResult& Result);
	UPROPERTY(Transient) TObjectPtr<UPDProfileSubsystem> Profile;
	bool bUsesProfileSaveState = false;

	IPDServiceTransport* FindTransport() const;
	bool Send(const FPDServiceRequest& Request);
	void StartTimeout();
	void StopTimeout();
	void StopFake();
	static FPDServiceResult MakeResult(const FPDServiceRequest& Request, EPDServiceResultCode Code);

	int64 NextRequestId = 0;
	FRequestContext RequestContext;
	FDelegateHandle WorldCleanupHandle;

	/** A listen host can complete inside Send before it returns. */
	FPDServiceResult LastCompletedResult;

	/** 결과를 기다리는 요청입니다. RequestId가 0이면 없습니다. */
	FPDServiceRequest PendingRequest;

	/** 시간이 지나 끝난 마지막 요청입니다. 다시 보내거나 늦게 온 결과를 받을 때 씁니다. */
	FPDServiceRequest RetryRequest;

	FTSTicker::FDelegateHandle TimeoutHandle;
	FTSTicker::FDelegateHandle FakeHandle;

	FPDServiceSaveNotification LatestSave;
	double LatestSaveChangedAt = -1.0;
};
