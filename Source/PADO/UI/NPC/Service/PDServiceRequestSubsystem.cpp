// Copyright PADO. All Rights Reserved.

#include "UI/NPC/Service/PDServiceRequestSubsystem.h"

#include "Engine/LocalPlayer.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "NPC/Service/PDServiceTransport.h"
#include "UI/PDUILog.h"

#if !UE_BUILD_SHIPPING
UPDServiceRequestSubsystem::FFakeResponse UPDServiceRequestSubsystem::FakeResponse;
#endif

void UPDServiceRequestSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	WorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddUObject(this, &ThisClass::HandleWorldCleanup);
	BindProfile();
	RefreshProfileSaveStates();
}

void UPDServiceRequestSubsystem::BindProfile()
{
	ULocalPlayer* Player = GetLocalPlayer();
	UGameInstance* Instance = Player ? Player->GetGameInstance() : nullptr;
	if (!Instance || (Instance->GetFirstGamePlayer() && Instance->GetFirstGamePlayer() != Player)) return;
	if (Profile) return;
	Profile = Instance->GetSubsystem<UPDProfileSubsystem>();
	if (!Profile) return;
	// 먼저 구독하고 현재 값을 읽어 창을 열기 전의 알림도 놓치지 않습니다.
	Profile->OnNPCFileSaveStateChanged.AddUniqueDynamic(this, &ThisClass::HandleProfileSaveStateChanged);
	Profile->OnProfileOperationComplete.AddUniqueDynamic(this, &ThisClass::HandleProfileOperationComplete);
	Profile->OnLoadComplete.AddUniqueDynamic(this, &ThisClass::HandleProfileLoaded);
	Profile->OnSaveComplete.AddUniqueDynamic(this, &ThisClass::HandleProfileSaved);
}

void UPDServiceRequestSubsystem::PlayerControllerChanged(APlayerController* NewPlayerController)
{
	Super::PlayerControllerChanged(NewPlayerController);
	if (RequestContext.Controller != TWeakObjectPtr<APlayerController>(NewPlayerController)) InvalidateRequest();
	BindProfile();
	RefreshProfileSaveStates();
}

UPDServiceRequestSubsystem::FRequestContext UPDServiceRequestSubsystem::GetRequestContext() const
{
	const auto* Player = GetLocalPlayer();
	return {Player ? Player->PlayerController.Get() : nullptr, Player ? Player->GetWorld() : nullptr,
		Profile ? Profile->GetBoundSessionId() : FGuid(), Profile ? Profile->GetSelectedProfileId() : FGuid()};
}

bool UPDServiceRequestSubsystem::IsBusy() const
{
	return PendingRequest.RequestId != 0 && RequestContext == GetRequestContext();
}

bool UPDServiceRequestSubsystem::CanRetry() const
{
	return PendingRequest.RequestId == 0 && RetryRequest.RequestId != 0 && RequestContext == GetRequestContext();
}

void UPDServiceRequestSubsystem::ResetObsoleteRequest()
{
	if ((PendingRequest.RequestId != 0 || RetryRequest.RequestId != 0) && RequestContext != GetRequestContext()) InvalidateRequest();
}

void UPDServiceRequestSubsystem::InvalidateRequest()
{
	const auto& Request = PendingRequest.RequestId != 0 ? PendingRequest : RetryRequest;
	if (Request.RequestId == 0) return;
	const FPDServiceResult Result = MakeResult(Request, EPDServiceResultCode::NoConnection);
	StopTimeout();
	StopFake();
	PendingRequest = FPDServiceRequest();
	RetryRequest = FPDServiceRequest();
	RequestContext = FRequestContext();
	OnServiceRequestComplete.Broadcast(Result);
}

void UPDServiceRequestSubsystem::HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources)
{
	if (World && World == RequestContext.World.Get()) InvalidateRequest();
}

void UPDServiceRequestSubsystem::RefreshProfileSaveStates()
{
	BindProfile();
	ResetObsoleteRequest();
	if (!Profile) return;
	if (!Profile->HasProfile())
	{
		if (bUsesProfileSaveState) SetDisplayedSave(nullptr);
		return;
	}
	bUsesProfileSaveState = true;
	const TArray<FPDServiceSaveNotification> States = Profile->GetNPCFileSaveStates();
	const FPDServiceSaveNotification* Latest = nullptr;
	for (const FPDServiceSaveNotification& State : States)
	{
		// 요청 번호는 문맥마다 다시 시작합니다. 영구 NPC 개정으로 최신 거래를 고릅니다.
		if (!Latest || State.Receipt.NpcRevision >= Latest->Receipt.NpcRevision) Latest = &State;
	}
	SetDisplayedSave(Latest);
}

void UPDServiceRequestSubsystem::SetDisplayedSave(const FPDServiceSaveNotification* Notification)
{
	const bool bHadState = HasSaveState();
	const bool bHasState = Notification && Notification->Receipt.NpcRequestId > 0;
	const bool bChanged = bHadState != bHasState || (bHasState &&
		(LatestSave.Receipt.ResultId != Notification->Receipt.ResultId || LatestSave.State != Notification->State
		|| LatestSave.SaveRequestId != Notification->SaveRequestId || LatestSave.Failure != Notification->Failure));
	LatestSave = Notification ? *Notification : FPDServiceSaveNotification();
	LatestSave.Error.Reset(); // 진단 내용은 기존과 같이 화면 문구에 넣지 않습니다.
	if (!bChanged) return;
	LatestSaveChangedAt = bHasState ? FPlatformTime::Seconds() : -1.0;
	OnSaveStateChanged.Broadcast();
}

void UPDServiceRequestSubsystem::HandleProfileSaveStateChanged(const FPDServiceSaveNotification& Notification)
{
	// 늦은 알림의 값 대신 선택 프로필의 최신 사본을 읽습니다.
	RefreshProfileSaveStates();
}

void UPDServiceRequestSubsystem::HandleProfileOperationComplete(const FPDProfileOperationResult& Result)
{
	RefreshProfileSaveStates();
}

void UPDServiceRequestSubsystem::HandleProfileLoaded(bool bSuccess, const FString& Error)
{
	RefreshProfileSaveStates();
}

void UPDServiceRequestSubsystem::HandleProfileSaved(const FPDProfileSaveResult& Result)
{
	RefreshProfileSaveStates();
}

void UPDServiceRequestSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupHandle);
	if (Profile)
	{
		Profile->OnNPCFileSaveStateChanged.RemoveDynamic(this, &ThisClass::HandleProfileSaveStateChanged);
		Profile->OnProfileOperationComplete.RemoveDynamic(this, &ThisClass::HandleProfileOperationComplete);
		Profile->OnLoadComplete.RemoveDynamic(this, &ThisClass::HandleProfileLoaded);
		Profile->OnSaveComplete.RemoveDynamic(this, &ThisClass::HandleProfileSaved);
	}
	Profile = nullptr;
	StopTimeout();
	StopFake();
	PendingRequest = FPDServiceRequest();
	RetryRequest = FPDServiceRequest();
	LatestSave = FPDServiceSaveNotification();
	LatestSaveChangedAt = -1.0;
	Super::Deinitialize();
}

FPDServiceResult UPDServiceRequestSubsystem::MakeResult(const FPDServiceRequest& Request, const EPDServiceResultCode Code)
{
	FPDServiceResult Result;
	Result.RequestId = Request.RequestId;
	Result.Service = Request.Service;
	Result.Code = Code;
	Result.NewRevision = Request.ViewRevision;
	Result.Error = UEnum::GetValueAsString(Code);
	return Result;
}

IPDServiceTransport* UPDServiceRequestSubsystem::FindTransport() const
{
	const ULocalPlayer* Player = GetLocalPlayer();
	APlayerController* Controller = Player ? Player->PlayerController.Get() : nullptr;
	if (!Controller)
	{
		return nullptr;
	}
	if (IPDServiceTransport* Transport = Cast<IPDServiceTransport>(Controller))
	{
		return Transport;
	}
	return Cast<IPDServiceTransport>(Controller->FindComponentByInterface(UPDServiceTransport::StaticClass()));
}

FPDServiceResult UPDServiceRequestSubsystem::RequestService(const FPDServiceRequest& Request)
{
	BindProfile();
	ResetObsoleteRequest();
	FPDServiceRequest Accepted = Request;
	Accepted.RequestId = 0;
	if (IsBusy())
	{
		return MakeResult(Accepted, EPDServiceResultCode::Busy);
	}
	if (Request.Service == EPDServiceType::None || Request.Quantity <= 0)
	{
		return MakeResult(Accepted, EPDServiceResultCode::InvalidRequest);
	}
	if (NextRequestId == MAX_int64)
	{
		return MakeResult(Accepted, EPDServiceResultCode::InvalidRequest);
	}
	Accepted.RequestId = ++NextRequestId;
	RequestContext = GetRequestContext();
	RetryRequest = FPDServiceRequest();
	PendingRequest = Accepted;
	if (!Send(Accepted))
	{
		PendingRequest = FPDServiceRequest();
		FPDServiceResult Rejected = MakeResult(Accepted, EPDServiceResultCode::NoConnection);
		Rejected.RequestId = 0;
		return Rejected;
	}
	if (LastCompletedResult.RequestId == Accepted.RequestId)
	{
		return LastCompletedResult;
	}
	if (PendingRequest.RequestId != Accepted.RequestId) return MakeResult(Accepted, EPDServiceResultCode::NoConnection);
	StartTimeout();
	return MakeResult(Accepted, EPDServiceResultCode::Pending);
}

FPDServiceResult UPDServiceRequestSubsystem::RetryLastRequest()
{
	ResetObsoleteRequest();
	if (!CanRetry())
	{
		return MakeResult(FPDServiceRequest(), IsBusy() ? EPDServiceResultCode::Busy : EPDServiceResultCode::InvalidRequest);
	}
	PendingRequest = RetryRequest;
	RetryRequest = FPDServiceRequest();
	const FPDServiceRequest Accepted = PendingRequest;
	if (!Send(Accepted))
	{
		// 보내지 못해도 다시 시도할 수 있게 남겨 둔다.
		RetryRequest = PendingRequest;
		PendingRequest = FPDServiceRequest();
		FPDServiceResult Rejected = MakeResult(RetryRequest, EPDServiceResultCode::NoConnection);
		Rejected.RequestId = 0;
		return Rejected;
	}
	if (LastCompletedResult.RequestId == Accepted.RequestId)
	{
		return LastCompletedResult;
	}
	if (PendingRequest.RequestId != Accepted.RequestId) return MakeResult(Accepted, EPDServiceResultCode::NoConnection);
	StartTimeout();
	return MakeResult(Accepted, EPDServiceResultCode::Pending);
}

bool UPDServiceRequestSubsystem::Send(const FPDServiceRequest& Request)
{
#if !UE_BUILD_SHIPPING
	if (FakeResponse.bEnabled)
	{
		StopFake();
		if (!FakeResponse.bSilent)
		{
			FakeHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Request](float)
			{
				FakeHandle.Reset();
				FPDServiceResult Result = MakeResult(Request, FakeResponse.Code);
				if (Result.IsSuccess())
				{
					const bool bGrants = Request.Service != EPDServiceType::QuestAccept && Request.Service != EPDServiceType::ResearchUpgrade
						&& Request.Service != EPDServiceType::SaveRetry;
					Result.DeliveredTo = bGrants ? FakeResponse.Delivery : EPDServiceDelivery::None;
					Result.SaveState = FakeResponse.SaveState;
					Result.NewRevision = Request.ViewRevision + 1;
				}
				else if (Result.Code == EPDServiceResultCode::NotEnoughItems && Request.TargetId.IsValid())
				{
					Result.Missing.Add({Request.TargetId, 2});
				}
				NotifyResult(Result);
				return false;
			}), FMath::Max(FakeResponse.Delay, 0.f));
		}
		UE_LOG(LogPDUI, Log, TEXT("Service request %lld (%s) answered by the fake responder."), Request.RequestId, *UEnum::GetValueAsString(Request.Service));
		return true;
	}
#endif
	IPDServiceTransport* Transport = FindTransport();
	return Transport && Transport->SendServiceRequest(Request);
}

bool UPDServiceRequestSubsystem::NotifyResult(const FPDServiceResult& Result)
{
	ResetObsoleteRequest();
	const bool bPending = Result.RequestId != 0 && Result.RequestId == PendingRequest.RequestId;
	// 시간이 지난 뒤 늦게 온 결과도 받는다. 서버는 이미 처리했으므로 다시 보낼 필요가 없다.
	const bool bLate = !bPending && Result.RequestId != 0 && Result.RequestId == RetryRequest.RequestId;
	if (!bPending && !bLate)
	{
		UE_LOG(LogPDUI, Verbose, TEXT("Ignored service result %lld (pending %lld)."), Result.RequestId, PendingRequest.RequestId);
		return false;
	}
	StopTimeout();
	const FPDServiceRequest CompletedRequest=bPending?PendingRequest:RetryRequest;
	PendingRequest = FPDServiceRequest();
	RetryRequest = FPDServiceRequest();
	LastCompletedResult = Result;
	OnServiceRequestComplete.Broadcast(Result);
	OnPresentationComplete.Broadcast(CompletedRequest,Result);
	return true;
}

bool UPDServiceRequestSubsystem::NotifyResultFor(const APlayerController* PlayerController, const FPDServiceResult& Result)
{
	const ULocalPlayer* Player = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	UPDServiceRequestSubsystem* Requests = Player ? Player->GetSubsystem<UPDServiceRequestSubsystem>() : nullptr;
	return Requests && Player->PlayerController.Get() == PlayerController && Requests->NotifyResult(Result);
}

bool UPDServiceRequestSubsystem::NotifySaveState(const FPDServiceSaveNotification& Notification)
{
	if (bUsesProfileSaveState || (Profile && Profile->HasProfile()))
	{
		RefreshProfileSaveStates();
		return HasSaveState() && LatestSave.Receipt.ResultId == Notification.Receipt.ResultId;
	}
	const FPDServiceCheckpointReceipt& Receipt = Notification.Receipt;
	if (Receipt.NpcRequestId <= 0)
	{
		return false;
	}
	const FPDServicePersistenceContext& Current = LatestSave.Receipt.Context;
	const bool bSameContext = HasSaveState() && Receipt.Context.SessionId == Current.SessionId && Receipt.Context.ProfileId == Current.ProfileId
		&& Receipt.Context.RequestContextId == Current.RequestContextId;
	// 저장은 요청마다 따로 알려 온다. 앞선 요청의 저장 결과가 최근 진행의 저장 표시를 바꾸면 안 된다.
	if (bSameContext && Receipt.NpcRequestId < LatestSave.Receipt.NpcRequestId)
	{
		UE_LOG(LogPDUI, Verbose, TEXT("Ignored save state of older request %lld (shown %lld)."), Receipt.NpcRequestId, LatestSave.Receipt.NpcRequestId);
		return false;
	}
	LatestSave = Notification;
	LatestSaveChangedAt = FPlatformTime::Seconds();
	OnSaveStateChanged.Broadcast();
	return true;
}

bool UPDServiceRequestSubsystem::NotifySaveStateFor(const APlayerController* PlayerController, const FPDServiceSaveNotification& Notification)
{
	const ULocalPlayer* Player = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	UPDServiceRequestSubsystem* Requests = Player ? Player->GetSubsystem<UPDServiceRequestSubsystem>() : nullptr;
	return Requests && Requests->NotifySaveState(Notification);
}

void UPDServiceRequestSubsystem::StartTimeout()
{
	StopTimeout();
	TimeoutHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, RequestId = PendingRequest.RequestId](float)
	{
		if (PendingRequest.RequestId != RequestId) return false;
		TimeoutHandle.Reset();
		ResetObsoleteRequest();
		if (!IsBusy())
		{
			return false;
		}
		RetryRequest = PendingRequest;
		PendingRequest = FPDServiceRequest();
		UE_LOG(LogPDUI, Warning, TEXT("Service request %lld (%s) got no result in %.1fs."), RetryRequest.RequestId,
			*UEnum::GetValueAsString(RetryRequest.Service), ResponseTimeout);
		OnServiceRequestComplete.Broadcast(MakeResult(RetryRequest, EPDServiceResultCode::TimedOut));
		return false;
	}), ResponseTimeout);
}

void UPDServiceRequestSubsystem::StopTimeout()
{
	if (TimeoutHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TimeoutHandle);
	}
	TimeoutHandle.Reset();
}

void UPDServiceRequestSubsystem::StopFake()
{
	if (FakeHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(FakeHandle);
	}
	FakeHandle.Reset();
}
