// Copyright Epic Games, Inc. All Rights Reserved.

#include "PDPlayerController.h"
#include "Character/PDFirstPersonAimComponent.h"
#include "UI/PDUISubsystem.h"
#include "NPC/Service/PDServiceComponent.h"
#include "Map/PDMapPingComponent.h"

#include "PADO.h"
#include "Core/Station/PDStationGameMode.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/PDRaidResultSubsystem.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/PDSessionProfileSubsystem.h"
#include "Containers/Ticker.h"
#include "TimerManager.h"
#include "Character/PDPlayerState.h"
#include "Character/PDClothingMaterialComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "Engine/GameInstance.h"
#include "Net/UnrealNetwork.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"
#include "Traversal/PDTraversalComponent.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/PDUILog.h"
#include "UI/PDUISubsystem.h"
#include "UI/Station/PDStationPreparationDoor.h"
#include "Settings/PDGameUserSettings.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"

void APDPlayerController::ClientOpenStationPreparation_Implementation(APDStationPreparationDoor* Door)
{
	FPDInteractionContextStruct Context;
	Context.Instigator = Cast<APDCharacterBase>(GetPawn());
	if (!IsLocalController() || !IsValid(Door) || Door->GetWorld() != GetWorld() || !Door->CanInteract_Implementation(Context)) return;
	if (ULocalPlayer* LocalPlayer = GetLocalPlayer())
		if (UPDUISubsystem* UI = LocalPlayer->GetSubsystem<UPDUISubsystem>()) UI->OpenStationPreparation();
}

namespace PDProfileConnection
{
	/** 최근 서버 접수 이력과 같은 전송 상한이며 클라이언트·서버 양쪽에서 검사합니다. */
	constexpr int32 MaxNPCReceiptsPerMessage = 128;
}

APDPlayerController::APDPlayerController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InventoryCommands = CreateDefaultSubobject<UPDInventoryCommandComponent>(TEXT("InventoryCommands"));
	NPCServices = CreateDefaultSubobject<UPDServiceComponent>(TEXT("NPCServices"));
	MapPings = CreateDefaultSubobject<UPDMapPingComponent>(TEXT("MapPings"));
}

void APDPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(APDPlayerController, bSessionProfileReady, COND_OwnerOnly);
}

void APDPlayerController::SetSessionProfileReady(bool bReady)
{
	if (HasAuthority())
	{
		bSessionProfileReady = bReady;
		if (APDStationGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr)
		{
			Mode->RefreshRegionAccess();
		}
	}
}

void APDPlayerController::Destroyed()
{
	if (HasAuthority() && GetWorld())
	{
		if (APDRaidGameMode* Mode = GetWorld()->GetAuthGameMode<APDRaidGameMode>())
		{
			Mode->NotifyControllerDisconnecting(this);
		}
	}
	Super::Destroyed();
}

void APDPlayerController::UpdateHiddenComponents(const FVector& ViewLocation, TSet<FPrimitiveComponentId>& HiddenComponents)
{
	Super::UpdateHiddenComponents(ViewLocation, HiddenComponents);

	// 관전도 현재 화면의 대상만 판정합니다. 다른 플레이어의 화면과 복제 상태는 바꾸지 않습니다.
	ATPSCharacterBase* ViewCharacter = IsLocalController() ? Cast<ATPSCharacterBase>(GetViewTarget()) : nullptr;
	const UCapsuleComponent* Capsule = IsValid(ViewCharacter) ? ViewCharacter->GetCapsuleComponent() : nullptr;
	USkeletalMeshComponent* Body = IsValid(ViewCharacter) ? ViewCharacter->GetMesh() : nullptr;
	if (!Capsule || !Body)
	{
		CameraHiddenCharacter.Reset();
		return;
	}

	// 원점까지의 구형 거리 대신 현재 캡슐을 사용해 머리 높이와 앉은 자세도 함께 처리합니다.
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float AxisHalfLength = FMath::Max(0.0f, Capsule->GetScaledCapsuleHalfHeight() - Radius);
	const FVector Center = Capsule->GetComponentLocation();
	const FVector Axis = Capsule->GetUpVector();
	const FVector ClosestAxisPoint = Center + Axis * FMath::Clamp(
		FVector::DotProduct(ViewLocation - Center, Axis), -AxisHalfLength, AxisHalfLength);
	const float Padding = FMath::Max(0.0f, CameraBodyHidePadding)
		+ (CameraHiddenCharacter.Get() == ViewCharacter ? FMath::Max(0.0f, CameraBodyShowHysteresis) : 0.0f);
	if (FVector::DistSquared(ViewLocation, ClosestAxisPoint) > FMath::Square(Radius + Padding))
	{
		CameraHiddenCharacter.Reset();
		return;
	}

	CameraHiddenCharacter = ViewCharacter;
	HiddenComponents.Add(Body->GetPrimitiveSceneId());
	TArray<USceneComponent*> AttachedComponents;
	Body->GetChildrenComponents(true, AttachedComponents);
	for (USceneComponent* Child : AttachedComponents)
	{
		if (const UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Child))
		{
			HiddenComponents.Add(Primitive->GetPrimitiveSceneId());
		}
	}
	// HiddenComponents는 매 화면마다 새로 만들어지므로 기존 Visibility/OwnerNoSee를 덮어쓰지 않습니다.
}

FString APDPlayerController::GetSessionProfileParticipantId() const
{
	return ProfileParticipantId;
}

UPDInventoryComponent* APDPlayerController::GetProfileInventory() const
{
	const APDPlayerState* State = GetPlayerState<APDPlayerState>();
	return State ? State->GetInventoryComponent() : nullptr;
}

UPDProfileSubsystem* APDPlayerController::GetLocalProfileSubsystem() const
{
	UGameInstance* Instance = GetGameInstance();
	return Instance && IsLocalController() ? Instance->GetSubsystem<UPDProfileSubsystem>() : nullptr;
}

UPDSessionProfileSubsystem* APDPlayerController::GetServerProfileSubsystem() const
{
	UGameInstance* Instance = GetGameInstance();
	return Instance && HasAuthority() ? Instance->GetSubsystem<UPDSessionProfileSubsystem>() : nullptr;
}

void APDPlayerController::InitializeSessionProfile()
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	APDPlayerState* State = GetPlayerState<APDPlayerState>();
	if (!Profiles || !State || bProfileInitializationFailed)
	{
		return;
	}
	if (ProfileParticipantId.IsEmpty())
	{
		/** 접속자의 ID는 서버 PlayerState에서 구합니다. RPC 인자로 참가자 ID를 받지 않습니다. */
		ProfileParticipantId = State->GetUniqueId().IsValid() ? State->GetUniqueId().ToString()
			: FString::Printf(TEXT("Offline_%s"), *FGuid::NewGuid().ToString());
	}
	if (Profiles->FindProfile(ProfileParticipantId))
	{
		FString Error;
		const bool bReady = InitializeNPCSessionProfile(Profiles, nullptr, Error);
		if (!bReady) { FailSessionProfileInitialization(Error); }
		UE_LOG(LogPDSession, Display, TEXT("PD.Profile.SessionRestore: Ready=%d Error=%s"), bReady, *Error);
	}
	else
	{
		SetSessionProfileReady(false);
		ClientRequestProfileSubmission(Profiles->GetSessionId());
	}
}

bool APDPlayerController::InitializeNPCSessionProfile(UPDSessionProfileSubsystem* Profiles,
	const FPDProfileData* Submitted, FString& OutError)
{
	OutError.Reset();
	if (!HasAuthority() || !Profiles || !PlayerState || !NPCServices || bProfileInitializationFailed)
	{
		OutError = TEXT("현재 서버 참가자의 물품·NPC 프로필을 초기화할 수 없습니다.");
		return false;
	}
	NPCProfileSubsystem = Profiles;
	if (!NPCProgressCommittedHandle.IsValid())
	{
		NPCProgressCommittedHandle = NPCServices->OnProgressCommitted.AddUObject(this, &ThisClass::HandleNPCProgressCommitted);
	}
	SetSessionProfileReady(false);
	const bool bReady = Profiles->InitializeNPCProfile(ProfileParticipantId, Submitted, GetProfileInventory(), NPCServices, OutError)
		&& !bProfileInitializationFailed;
	SetSessionProfileReady(bReady);
	if (bReady)
	{
		const FPDSessionPlayerProfile* SessionProfile = Profiles->FindProfile(ProfileParticipantId);
		if (auto* State = GetPlayerState<APDPlayerState>())
		{
			State->SetClothingSelection(SessionProfile->Clothing);
			if (GetWorld()->GetAuthGameMode<APDStationGameMode>()) State->RestoreRaidReturnWeapon();
		}
		NPCServices->RefreshQuestGoals();
		TArray<FPDServiceCheckpointReceipt> Receipts;
		for (const FPDSessionNPCReceipt& Entry : Profiles->FindProfile(ProfileParticipantId)->NPCReceipts) { Receipts.Add(Entry.Receipt); }
		ClientSyncNPCProfileReceipts(Profiles->GetSessionId(), Receipts);
	}
	return bReady;
}

void APDPlayerController::ClientSyncNPCProfileReceipts_Implementation(FGuid SessionId, const TArray<FPDServiceCheckpointReceipt>& Receipts)
{
	UPDProfileSubsystem* Profile = GetLocalProfileSubsystem();
	FString Error;
	if (!Profile || Receipts.Num() > PDProfileConnection::MaxNPCReceiptsPerMessage || !Profile->BindSession(SessionId, Error)) { return; }
	ProfileSessionId = SessionId;
	BindProfileCallbacks();
	if (!Profile->SynchronizeNPCReceipts(SessionId, Receipts)) { return; }
	TArray<FPDServiceSaveNotification> Current;
	for (const FPDServiceSaveNotification& Notice : Profile->GetNPCFileSaveStates())
	{
		if (Receipts.ContainsByPredicate([&](const FPDServiceCheckpointReceipt& Receipt) { return Receipt.ResultId == Notice.Receipt.ResultId; }))
		{
			Current.Add(Notice);
		}
	}
	if (!Current.IsEmpty()) { ServerNPCFileSaveStates(Current); }
}

void APDPlayerController::HandleNPCFileSaveStateChanged(const FPDServiceSaveNotification& Notification)
{
	if (!IsLocalController() || !GetWorld() || Notification.Receipt.Context.SessionId != ProfileSessionId
		|| Notification.State == EPDServiceFileSaveState::NotScheduled || GetWorldTimerManager().TimerExists(NPCFileStateReportTimer)) { return; }
	NPCFileStateReportTimer = GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]
	{
		const UPDProfileSubsystem* Profile = GetLocalProfileSubsystem();
		if (!Profile) { return; }
		TArray<FPDServiceSaveNotification> Batch;
		for (const FPDServiceSaveNotification& Notice : Profile->GetNPCFileSaveStates())
		{
			if (Notice.Receipt.Context.SessionId != ProfileSessionId || Notice.State == EPDServiceFileSaveState::NotScheduled) { continue; }
			Batch.Add(Notice);
			if (Batch.Num() == PDProfileConnection::MaxNPCReceiptsPerMessage) { ServerNPCFileSaveStates(Batch); Batch.Reset(); }
		}
		if (!Batch.IsEmpty()) { ServerNPCFileSaveStates(Batch); }
	}));
}

void APDPlayerController::ServerNPCFileSaveStates_Implementation(const TArray<FPDServiceSaveNotification>& Notifications)
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	if (!Profiles || !IsSessionProfileReady() || bProfileInitializationFailed || Notifications.Num() > PDProfileConnection::MaxNPCReceiptsPerMessage) { return; }
	for (const FPDServiceSaveNotification& Notice : Notifications) { Profiles->ApplyNPCFileSaveState(ProfileParticipantId, Notice); }
}

void APDPlayerController::HandleNPCProgressCommitted(const FPDServiceCommittedSnapshot& Snapshot)
{
	UPDSessionProfileSubsystem* Profiles = NPCProfileSubsystem.Get();
	const FPDSessionPlayerProfile* Profile = Profiles ? Profiles->FindProfile(ProfileParticipantId) : nullptr;
	/** 옛 복원 세대·다른 소유자의 이벤트로 현재 준비 상태를 내리거나 데이터를 바꾸지 않습니다. */
	if (!HasAuthority() || !IsSessionProfileReady() || bProfileInitializationFailed || !NPCServices || !Profile
		|| !NPCServices->IsProgressRestored() || Snapshot.Context != NPCServices->GetPersistenceContext()
		|| Snapshot.Context != Profile->NPCContext)
	{
		return;
	}
	FPDServiceCheckpointReceipt Receipt;
	FString Error;
	if (!Profiles->AcceptNPCCommittedSnapshot(ProfileParticipantId, Snapshot, GetProfileInventory(), Receipt, Error))
	{
		/** 보관 범위를 지난 중복·옛 통지는 무시하지만 새 거래의 접수 실패는 서비스 이용을 중단합니다. */
		if (Snapshot.NpcRequestId <= Profile->LastNPCRequestId && Snapshot.Progress.Revision <= Profile->RuntimeNPCProgress.Revision)
		{
			UE_LOG(LogPDSession, Warning, TEXT("PD.Profile.NPCCommit: old or conflicting result ignored. %s"), *Error);
			return;
		}
		FailSessionProfileInitialization(Error);
		return;
	}
	if (!NPCServices->NotifyCheckpointAccepted(Receipt))
	{
		FailSessionProfileInitialization(TEXT("NPC 확정 결과의 코어 접수 알림을 연결하지 못했습니다."));
		return;
	}
	ClientSyncNPCProfileReceipts(Profiles->GetSessionId(), {Receipt});
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.NPCCommit: Request=%lld NPCRevision=%lld Result=%s FileState=NotScheduled"),
		Receipt.NpcRequestId, Receipt.NpcRevision, *Receipt.ResultId.ToString());
}

void APDPlayerController::FailSessionProfileInitialization(const FString& Error)
{
	if (!HasAuthority() || bProfileInitializationFailed) { return; }
	bProfileInitializationFailed = true;
	SetSessionProfileReady(false);
	if (NPCServices) { NPCServices->AbortProgressRestore(NPCServices->GetPersistenceContext()); }
	if (APDStationGameMode* Station = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr)
	{
		Station->RejectProfileInitialization(this);
	}
	UE_LOG(LogPDSession, Warning, TEXT("PD.Profile.NPCRestore: admission aborted; original profile retained. %s"), *Error);
	if (GetWorld() && GetGameInstance())
	{
		/** NPC·인벤토리 동기 콜백이 끝난 뒤 기존 세션 정리·메뉴 복귀만 요청합니다. 부분 상태를 저장하지 않습니다. */
		ProfileInitializationFailureTimer = GetWorldTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateWeakLambda(this, [this, Failure = Error.Left(512)] { ClientProfileInitializationFailed(Failure); }));
	}
}

void APDPlayerController::ClientProfileInitializationFailed_Implementation(const FString& Error)
{
	bProfileInitializationFailed = true;
	ClientStationRequestResult(TEXT("ProfileRestore"), false, Error);
	if (UPDProfileSubsystem* Profile = GetLocalProfileSubsystem()) { Profile->ReleaseSessionBinding(); }
	if (UGameInstance* Instance = GetGameInstance())
	{
		if (UPDGameFlowSubsystem* Flow = Instance->GetSubsystem<UPDGameFlowSubsystem>()) { Flow->BeginApprovedMainMenuReturn(); }
	}
}

void APDPlayerController::BindProfileCallbacks()
{
	if (UPDProfileSubsystem* Profile = GetLocalProfileSubsystem())
	{
		Profile->OnSaveComplete.AddUniqueDynamic(this, &ThisClass::HandleProfileSaveComplete);
		Profile->OnLoadComplete.AddUniqueDynamic(this, &ThisClass::HandleProfileLoadComplete);
		Profile->OnNPCFileSaveStateChanged.AddUniqueDynamic(this, &ThisClass::HandleNPCFileSaveStateChanged);
	}
}

void APDPlayerController::UnbindProfileCallbacks()
{
	if (UPDProfileSubsystem* Profile = GetLocalProfileSubsystem())
	{
		Profile->OnSaveComplete.RemoveDynamic(this, &ThisClass::HandleProfileSaveComplete);
		Profile->OnLoadComplete.RemoveDynamic(this, &ThisClass::HandleProfileLoadComplete);
		Profile->OnNPCFileSaveStateChanged.RemoveDynamic(this, &ThisClass::HandleNPCFileSaveStateChanged);
	}
}

void APDPlayerController::RequestSubmitProfile()
{
	if (IsLocalController())
	{
		ServerRequestProfileSubmission();
	}
}

void APDPlayerController::ServerRequestProfileSubmission_Implementation()
{
	if (bProfileInitializationFailed || ProfileParticipantId.IsEmpty() || !GetWorld()
		|| (!GetWorld()->GetAuthGameMode<APDStationGameMode>() && !GetWorld()->GetAuthGameMode<APDRaidGameMode>())) { return; }
	if (const UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem())
	{
		ClientRequestProfileSubmission(Profiles->GetSessionId());
	}
}

void APDPlayerController::ClientRequestProfileSubmission_Implementation(FGuid SessionId)
{
	if (ProfileSessionId != SessionId)
	{
		bProfileSubmissionAccepted = false;
	}
	ProfileSessionId = SessionId;
	BindProfileCallbacks();
	UPDProfileSubsystem* Profile = GetLocalProfileSubsystem();
	FString Error;
	if (!Profile || Profile->IsBusy() || Profile->IsDirty() || !Profile->BindSession(SessionId, Error))
	{
		UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Submit: 프로필 로드와 저장을 완료한 뒤 PD.Profile Submit을 사용하세요. %s"), *Error);
		return;
	}
	FPDProfileData Submitted = Profile->GetProfile();
	if (!Submitted.bHasItemSnapshot)
	{
		Submitted.Items = FPDPersonalItemSnapshot();
	}
	if (!UPDSessionProfileSubsystem::IsWithinTransportLimits(Submitted.Items))
	{
		Profile->ReleaseSessionBinding();
		UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Submit: 아이템 전송 한도를 초과했습니다."));
		return;
	}
	ServerSubmitProfile(Submitted);
}

void APDPlayerController::ServerSubmitProfile_Implementation(const FPDProfileData& Submitted)
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	FString Error = TEXT("서버 프로필 또는 전송 상태가 올바르지 않습니다.");
	if (IsSessionProfileReady())
	{
		const FPDSessionPlayerProfile* Existing = Profiles ? Profiles->FindProfile(ProfileParticipantId) : nullptr;
		const bool bSameProfile = Existing && Existing->ProfileId == Submitted.ProfileId;
		ClientProfileSubmissionResult(bSameProfile, bSameProfile ? FString() : TEXT("세션 중 개인 프로필을 교체할 수 없습니다."));
		return;
	}
	const bool bSuccess = Profiles && !ProfileParticipantId.IsEmpty() && !bProfileInitializationFailed
		&& UPDSessionProfileSubsystem::IsWithinTransportLimits(Submitted.Items)
		&& InitializeNPCSessionProfile(Profiles, &Submitted, Error);
	if (!bSuccess && !bProfileInitializationFailed) { FailSessionProfileInitialization(Error); }
	ClientProfileSubmissionResult(bSuccess, Error);
}

void APDPlayerController::ClientProfileSubmissionResult_Implementation(bool bSuccess, const FString& Error)
{
	if (bSuccess)
	{
		bProfileSubmissionAccepted = true;
	}
	if (!bSuccess && !bProfileSubmissionAccepted)
	{
		if (UPDProfileSubsystem* Profile = GetLocalProfileSubsystem())
		{
			Profile->ReleaseSessionBinding();
		}
	}
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.SubmitComplete: Success=%d Error=%s"), bSuccess, *Error);
}

void APDPlayerController::HandleProfileLoadComplete(bool bSuccess, const FString& Error)
{
	if (bSuccess && ProfileSessionId.IsValid())
	{
		RequestSubmitProfile();
	}
}

bool APDPlayerController::CaptureSessionProfile(FString& OutError, const bool bForRaidReturn)
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	if (!Profiles || !IsSessionProfileReady())
	{
		OutError = TEXT("참가자의 서버 프로필 초기화가 필요합니다.");
		return false;
	}
	return bForRaidReturn
		? Profiles->CaptureRuntimeForRaidReturn(ProfileParticipantId, GetProfileInventory(), OutError)
		: Profiles->CaptureRuntime(ProfileParticipantId, GetProfileInventory(), OutError);
}

bool APDPlayerController::TrySaveProfileCheckpoint(FString& OutError, const bool bRaidExtraction, const bool bRaidResult)
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	FPDProfileCheckpoint Checkpoint;
	if (!Profiles || !IsSessionProfileReady())
	{
		OutError = TEXT("참가자의 서버 프로필 초기화가 필요합니다.");
		return false;
	}
	const APDRaidGameMode* RaidMode = GetWorld() ? GetWorld()->GetAuthGameMode<APDRaidGameMode>() : nullptr;
	const bool bCreated = RaidMode && (bRaidExtraction || bRaidResult)
		? Profiles->CreateRaidResultCheckpoint(ProfileParticipantId, GetProfileInventory(), RaidMode->GetRaidId(), Checkpoint, OutError)
		: Profiles->CreateCheckpoint(ProfileParticipantId, GetProfileInventory(), Checkpoint, OutError);
	if (!bCreated)
	{
		return false;
	}
	ClientSaveProfileCheckpoint(Checkpoint, bRaidExtraction);
	return true;
}

void APDPlayerController::NotifyQuestProgressChanged()
{
	if(!HasAuthority() || !IsSessionProfileReady() || !NPCServices) return;
	auto* Profiles=GetServerProfileSubsystem(); FString Error;
	if(!Profiles || !Profiles->CaptureQuestProgress(ProfileParticipantId,*NPCServices,Error))
	{
		UE_LOG(LogPDSession,Warning,TEXT("Quest progress cache rejected: %s"),*Error);return;
	}
	if (GetWorld()->GetAuthGameMode<APDRaidGameMode>())
	{
		// Keep combat progress in the server cache. Extraction, death and exit already
		// capture it in their checkpoint; a kill must not serialize the entire profile.
		bQuestProgressSavePending = false;
		GetWorldTimerManager().ClearTimer(QuestProgressSaveTimer);
		return;
	}
	bQuestProgressSavePending=true;
	if(!GetWorldTimerManager().IsTimerActive(QuestProgressSaveTimer))
		GetWorldTimerManager().SetTimer(QuestProgressSaveTimer,this,&ThisClass::FlushQuestProgressSave,.5f,true);
}

void APDPlayerController::FlushQuestProgressSave()
{
	if(bQuestProgressSavePending)
	{
		FString Error;
		if(IsSessionProfileReady() && TrySaveProfileCheckpoint(Error)) bQuestProgressSavePending=false;
	}
	if(!bQuestProgressSavePending) GetWorldTimerManager().ClearTimer(QuestProgressSaveTimer);
}

bool APDPlayerController::TrySaveRaidStartCheckpoint(const FGuid& RaidId, FString& OutError)
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	FPDProfileCheckpoint Checkpoint;
	if (!Profiles || !IsSessionProfileReady()
		|| !Profiles->CreateRaidStartCheckpoint(ProfileParticipantId, GetProfileInventory(), RaidId, Checkpoint, OutError))
	{
		return false;
	}
	ClientSaveProfileCheckpoint(Checkpoint);
	return true;
}

void APDPlayerController::ClientSaveProfileCheckpoint_Implementation(const FPDProfileCheckpoint& Checkpoint, const bool bRaidExtraction)
{
	if (bRaidExtraction && Checkpoint.SessionId.IsValid() && Checkpoint.ResultId.IsValid() && Checkpoint.SessionId == ProfileSessionId)
	{
		/** 저장 접수·완료와 탈출 성공은 별개입니다. 다른 Actor 채널의 GameState 도착 순서에 의존하지 않습니다. */
		ConfirmedExtractionWorld = GetWorld();
	}
	BindProfileCallbacks();
	if (bIssuingProfileSave || (PendingProfileRequestId != 0
		&& (PendingProfileResultId == Checkpoint.ResultId || !Checkpoint.ResolvedRaidId.IsValid() || Checkpoint.ActiveRaidId.IsValid())))
	{
		/** 중복·일반 결과는 기다리되 최신 레이드 확정 결과는 기존 큐에 추가하고 그 요청만 추적합니다. */
		return;
	}
	UPDProfileSubsystem* Profile = GetLocalProfileSubsystem();
	FString Error;
	// Seamless travel can deliver this RPC before the owning PlayerState channel.
	// Wait for its validator before committing; keep the normal file save and ACK.
	if (Profile && Profile->HasProfile() && Checkpoint.ActiveRaidId.IsValid()
		&& Checkpoint.SessionId == ProfileSessionId && !GetProfileInventory()
		&& UPDSessionProfileSubsystem::IsWithinTransportLimits(Checkpoint.Items))
	{
		const TWeakObjectPtr<UWorld> CheckpointWorld(GetWorld());
		const double Deadline = FPlatformTime::Seconds() + 10.;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,
			[this, CheckpointWorld, Checkpoint, bRaidExtraction, Deadline](float)
			{
				if (!CheckpointWorld.IsValid() || GetWorld() != CheckpointWorld.Get() || ProfileSessionId != Checkpoint.SessionId) return false;
				if (!GetProfileInventory())
				{
					if (FPlatformTime::Seconds() < Deadline) return true;
					ServerProfileCheckpointSaved(Checkpoint.ResultId, false, 0, TEXT("출격 기록을 검증할 개인 인벤토리 복제를 기다리다 시간이 초과됐습니다."));
					return false;
				}
				ClientSaveProfileCheckpoint_Implementation(Checkpoint, bRaidExtraction);
				return false;
			}), .1f);
		return;
	}
	if (!Profile || !UPDSessionProfileSubsystem::IsWithinTransportLimits(Checkpoint.Items) || !Profile->CommitCheckpoint(Checkpoint, GetProfileInventory(), Error))
	{
		ServerProfileCheckpointSaved(Checkpoint.ResultId, false, 0, Error.IsEmpty() ? TEXT("로컬 프로필 또는 검증 조건이 준비되지 않았습니다.") : Error);
		return;
	}
	PendingProfileResultId = Checkpoint.ResultId;
	/** 엔진의 즉시 실패 콜백도 반환 ID 설정 뒤에 처리하도록 보관합니다. */
	bIssuingProfileSave = true;
	PendingProfileRequestId = Profile->RequestSave(Error);
	bIssuingProfileSave = false;
	if (ImmediateProfileSaveResult.IsSet())
	{
		const FPDProfileSaveResult Result = ImmediateProfileSaveResult.GetValue();
		ImmediateProfileSaveResult.Reset();
		HandleProfileSaveComplete(Result);
	}
	else if (PendingProfileRequestId == 0)
	{
		ServerProfileCheckpointSaved(PendingProfileResultId, false, 0, Error);
		PendingProfileResultId.Invalidate();
	}
}

void APDPlayerController::HandleProfileSaveComplete(const FPDProfileSaveResult& Result)
{
	if (bIssuingProfileSave)
	{
		ImmediateProfileSaveResult = Result;
		return;
	}
	if (Result.RequestId != PendingProfileRequestId || PendingProfileRequestId == 0)
	{
		return;
	}
	const FGuid ResultId = PendingProfileResultId;
	PendingProfileRequestId = 0;
	PendingProfileResultId.Invalidate();
	ServerProfileCheckpointSaved(ResultId, Result.bSuccess, Result.ProfileRevision, Result.Error);
}

void APDPlayerController::ServerProfileCheckpointSaved_Implementation(FGuid ResultId, bool bSuccess, int64 ProfileRevision, const FString& Error)
{
	UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	const bool bAccepted = Profiles && Profiles->AcknowledgeCheckpoint(ProfileParticipantId, ResultId, bSuccess, ProfileRevision, Error);
	if (bAccepted && ResultId == PendingClothingCheckpointId)
	{
		if (bSuccess) PendingClothingCheckpointId.Invalidate();
		ClientStationRequestResult(TEXT("Clothing"), bSuccess, Error.Left(256));
	}
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.CheckpointAck: Result=%s Accepted=%d Success=%d Revision=%lld Error=%s"),
		*ResultId.ToString(), bAccepted, bSuccess, ProfileRevision, *Error.Left(256));
	if (bAccepted && !bSuccess)
	{
		if (const APDRaidGameState* Raid = GetWorld()->GetGameState<APDRaidGameState>(); Raid && !Raid->HasMatchStarted())
		{
			ClientStationRequestResult(TEXT("RaidStartSave"), false, TEXT("출격 기록 저장에 실패하여 시작을 보류합니다. 저장 결과를 재시도하거나 나가기를 선택하세요."));
		}
		if (const APDStationGameState* State = GetWorld()->GetGameState<APDStationGameState>(); State && State->IsPlayerExiting(PlayerState))
		{
			ClientStationRequestResult(TEXT("ExitSave"), false, Error.Left(256));
		}
	}
}

void APDPlayerController::RequestStationClothing(const FPDClothingSelection& Selection)
{
	if (IsLocalController()) ServerSetStationClothing(Selection);
}

void APDPlayerController::ServerSetStationClothing_Implementation(const FPDClothingSelection& Selection)
{
	static const FName Request(TEXT("Clothing"));
	const auto* Station = GetWorld() ? GetWorld()->GetGameState<APDStationGameState>() : nullptr;
	auto* State = GetPlayerState<APDPlayerState>();
	const auto* PlayerPawn = Cast<ATPSCharacterBase>(GetPawn());
	auto* Profiles = GetServerProfileSubsystem();
	const FPDSessionPlayerProfile* Profile = Profiles ? Profiles->FindProfile(ProfileParticipantId) : nullptr;
	if (!Station || !Station->CanExchangeItems(State) || !IsSessionProfileReady() || !Profile || !PlayerPawn)
	{
		ClientStationRequestResult(Request, false, TEXT("정거장 준비 전에 의상을 변경할 수 있습니다."));
		return;
	}
	if (PlayerPawn->GetClothingMaterialComponent()->ResolveSelection(Selection) != Selection)
	{
		ClientStationRequestResult(Request, false, TEXT("이 캐릭터에 적용할 수 없는 의상입니다."));
		return;
	}
	if (Profile->HasUnfinishedCheckpoint() && Profile->Checkpoint.ResultId == PendingClothingCheckpointId
		&& Profile->Clothing == Selection)
	{
		ClientSaveProfileCheckpoint(Profile->Checkpoint);
		return;
	}
	if (!Profile->HasUnfinishedCheckpoint() && Profile->Clothing == Selection)
	{
		ClientStationRequestResult(Request, true, FString());
		return;
	}
	FPDProfileCheckpoint Checkpoint;
	FString Error;
	if (!Profiles->CreateClothingCheckpoint(ProfileParticipantId, GetProfileInventory(), Selection, Checkpoint, Error))
	{
		ClientStationRequestResult(Request, false, Error);
		return;
	}
	PendingClothingCheckpointId = Checkpoint.ResultId;
	State->SetClothingSelection(Selection);
	ClientSaveProfileCheckpoint(Checkpoint);
}

void APDPlayerController::RequestRetryProfileCheckpoint()
{
	if (HasAuthority())
	{
		ServerRetryProfileCheckpoint_Implementation();
	}
	else if (IsLocalController())
	{
		ServerRetryProfileCheckpoint();
	}
}

void APDPlayerController::ServerRetryProfileCheckpoint_Implementation()
{
	const UPDSessionProfileSubsystem* Profiles = GetServerProfileSubsystem();
	const FPDSessionPlayerProfile* Profile = Profiles ? Profiles->FindProfile(ProfileParticipantId) : nullptr;
	if (Profile && Profile->HasUnfinishedCheckpoint())
	{
		ClientSaveProfileCheckpoint(Profile->Checkpoint);
	}
}

void APDPlayerController::BeginPlay()
{
	Super::BeginPlay();

	// 상자·시체·창고를 열면 서버가 알려 온다. 그때 인벤토리 화면을 함께 연다.
	if (IsLocalPlayerController())
	{
		InventoryCommands->OnOpenedContainerChanged.AddDynamic(this, &ThisClass::HandleOpenedContainerChanged);
	}
}

ASpectatorPawn* APDPlayerController::SpawnSpectatorPawn()
{
	if (GetWorld() && GetWorld()->GetGameState<APDRaidGameState>())
	{
		return nullptr;
	}
	return Super::SpawnSpectatorPawn();
}

void APDPlayerController::AutoManageActiveCameraTarget(AActor* SuggestedTarget)
{
	if (IsInState(NAME_Spectating) && GetWorld() && GetWorld()->GetGameState<APDRaidGameState>())
	{
		return;
	}
	Super::AutoManageActiveCameraTarget(SuggestedTarget);
}

void APDPlayerController::RequestSetStationReady(const bool bReady)
{
	if (IsLocalController())
	{
		ServerSetStationReady(bReady);
	}
}

void APDPlayerController::RequestStartStationRaid()
{
	if (IsLocalController())
	{
		ServerStartStationRaid();
	}
}

void APDPlayerController::ServerSetStationReady_Implementation(const bool bReady)
{
	APDStationGameMode* StationMode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
	FString Reason = TEXT("The current world is not a station.");
	const bool bSuccess = StationMode && StationMode->TrySetPlayerReady(this, bReady, Reason);
	ClientStationRequestResult(TEXT("Ready"), bSuccess, Reason);
}

void APDPlayerController::ServerStartStationRaid_Implementation()
{
	APDStationGameMode* StationMode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
	FString Reason = TEXT("The current world is not a station.");
	const bool bSuccess = StationMode && StationMode->TryApproveRaidStart(this, Reason);
	ClientStationRequestResult(TEXT("Start"), bSuccess, Reason);
}

void APDPlayerController::RequestSelectStationRegion(const FName RegionId)
{
	if (IsLocalController())
	{
		ServerSelectStationRegion(RegionId);
	}
}

void APDPlayerController::ServerSelectStationRegion_Implementation(const FName RegionId)
{
	APDStationGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
	FPDRegionAccessResult Result;
	Result.RegionId = RegionId;
	Result.Reason = TEXT("현재 월드가 정거장이 아닙니다.");
	if (Mode)
	{
		Result = Mode->TrySelectRegion(this, RegionId);
	}
	ClientStationRegionResult(Result);
}

void APDPlayerController::ClientStationRegionResult_Implementation(const FPDRegionAccessResult& Result)
{
	OnStationRegionResult.Broadcast(Result);
	ClientStationRequestResult(TEXT("SelectRegion"), Result.Code == EPDRegionAccessCode::Allowed, Result.Reason);
}

void APDPlayerController::ClientStationRequestResult_Implementation(const FName Request, const bool bSuccess, const FString& Reason)
{
	UE_LOG(LogPDSession, Display, TEXT("Station request %s: %s %s"), *Request.ToString(), bSuccess ? TEXT("Accepted") : TEXT("Rejected"), *Reason);
	OnStationRequestResult.Broadcast(Request, bSuccess, Reason);
}

void APDPlayerController::RequestRespondStationExitVote(const FGuid VoteId, const bool bAgree)
{
	if (IsLocalController())
	{
		ServerRespondStationExitVote(VoteId, bAgree);
	}
}

void APDPlayerController::RequestCancelStationExitVote(const FGuid VoteId)
{
	if (IsLocalController())
	{
		ServerCancelStationExitVote(VoteId);
	}
}

void APDPlayerController::RequestLeaveStation()
{
	if (IsLocalController())
	{
		ServerLeaveStation();
	}
}

void APDPlayerController::RequestLeaveSession()
{
	if (!IsLocalController())
	{
		return;
	}
	if (GetWorld() && GetWorld()->GetGameState<APDRaidGameState>())
	{
		ServerLeaveRaid();
	}
	else
	{
		RequestLeaveStation();
	}
}

void APDPlayerController::ServerLeaveRaid_Implementation()
{
	APDRaidGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDRaidGameMode>() : nullptr;
	FString Error;
	const bool bSuccess = Mode && Mode->TryLeaveRaid(this, Error);
	ClientStationRequestResult(TEXT("LeaveRaid"), bSuccess, Mode ? Error : TEXT("레이드에서만 요청할 수 있습니다."));
}

void APDPlayerController::ServerRespondStationExitVote_Implementation(const FGuid VoteId, const bool bAgree)
{
	APDStationGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
	FString Error;
	const bool bSuccess = Mode && Mode->TryRespondExitVote(this, VoteId, bAgree, Error);
	ClientStationRequestResult(TEXT("ExitVoteResponse"), bSuccess, Mode ? Error : TEXT("정거장에서만 요청할 수 있습니다."));
}

void APDPlayerController::ServerCancelStationExitVote_Implementation(const FGuid VoteId)
{
	APDStationGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
	FString Error;
	const bool bSuccess = Mode && Mode->TryCancelExitVote(this, VoteId, Error);
	ClientStationRequestResult(TEXT("ExitVoteCancel"), bSuccess, Mode ? Error : TEXT("정거장에서만 요청할 수 있습니다."));
}

void APDPlayerController::ServerLeaveStation_Implementation()
{
	APDStationGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDStationGameMode>() : nullptr;
	FString Error;
	const bool bSuccess = Mode && Mode->TryLeaveStation(this, Error);
	ClientStationRequestResult(TEXT("Leave"), bSuccess, Mode ? Error : TEXT("정거장에서만 요청할 수 있습니다."));
}

void APDPlayerController::ServerAcknowledgeRaidResult_Implementation(FGuid ResultRaidId)
{
	if (APDRaidGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDRaidGameMode>() : nullptr)
	{
		Mode->AcknowledgeRaidResult(this, ResultRaidId);
	}
}

void APDPlayerController::ClientNotifyRaidResult_Implementation(bool bExtracted, bool bPartyResolved, bool bPlayExtractionCinematic)
{
	if (IsPlayingRaidExtractionCinematic() || (bExtracted && bPlayExtractionCinematic && TryPlayRaidExtractionCinematic(bPartyResolved)))
	{
		return;
	}
	ShowRaidResult(bExtracted, bPartyResolved);
}

void APDPlayerController::ShowRaidResult(bool bExtracted, bool bPartyResolved)
{
	if (ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UPDUISubsystem* UI = LocalPlayer->GetSubsystem<UPDUISubsystem>())
		{
			UI->PresentRaidResult(bExtracted, bPartyResolved);
		}
	}
}

void APDPlayerController::ClientHoldRaidSpectatorView_Implementation()
{
	if (UPDUISubsystem* UI = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UPDUISubsystem>() : nullptr)
	{
		UI->HoldRaidSpectatorView();
	}
}

void APDPlayerController::ClientReceiveRaidResultPresentation_Implementation(const FPDRaidResultPresentation& Result)
{
	if (UGameInstance* Instance = GetGameInstance())
	{
		if (UPDRaidResultSubsystem* Results = Instance->GetSubsystem<UPDRaidResultSubsystem>())
		{
			Results->PublishConfirmedResult(Result);
		}
	}
}

void APDPlayerController::ClientReceiveRaidOutcomePreview_Implementation(const FPDRaidResultPresentation& Result)
{
	if (UGameInstance* Instance = GetGameInstance())
	{
		if (UPDRaidResultSubsystem* Results = Instance->GetSubsystem<UPDRaidResultSubsystem>())
		{
			Results->SetOutcomePreview(Result);
		}
	}
}

void APDPlayerController::ClientClearRaidResultPresentation_Implementation(const FGuid NewRaidId)
{
	if (UGameInstance* Instance = GetGameInstance())
	{
		if (UPDRaidResultSubsystem* Results = Instance->GetSubsystem<UPDRaidResultSubsystem>())
		{
			Results->ClearForNewRaid(NewRaidId);
		}
	}
}

void APDPlayerController::ClientReturnToMainMenu_Implementation(const FPDProfileCheckpoint& FinalCheckpoint, const bool bApplyRaidLoss)
{
	ClearRaidExtractionCinematic();
	/** 이전 파일 저장이 진행 중이어도 최종 상태를 사본으로 큐에 넣습니다. RPC 완료 응답은 종료 조건이 아닙니다. */
	UPDProfileSubsystem* Profile = GetLocalProfileSubsystem();
	FString Error;
	bool bCommitted = FinalCheckpoint.ResultId.IsValid() && Profile
		&& UPDSessionProfileSubsystem::IsWithinTransportLimits(FinalCheckpoint.Items)
		&& Profile->CommitCheckpoint(FinalCheckpoint, GetProfileInventory(), Error);
	if (!bCommitted && bApplyRaidLoss && Profile)
	{
		/** 손실 승인 후 검증 객체가 사라져도 출격 전 휴대품을 로컬 캐시에 되살리지 않습니다. */
		bCommitted = Profile->CommitDisconnectedRaidLoss(Error);
	}
	else if (!bCommitted && Profile)
	{
		const APDRaidGameState* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
		if (Raid && !Raid->HasMatchStarted())
		{
			/** 시작 전 정상 취소는 검증된 캐시의 물품을 유지하고 미완료 기록만 해제합니다. */
			bCommitted = Profile->CancelRaidBeforeStart(Error);
		}
	}
	if (!bCommitted || Profile->RequestSave(Error, true) == 0)
	{
		ClientStationRequestResult(TEXT("ExitSave"), false,
			Error.IsEmpty() ? TEXT("최종 저장을 요청하지 못했습니다. 마지막 저장 완료 데이터만 복구할 수 있습니다.") : Error);
	}
	else
	{
		ClientStationRequestResult(TEXT("ExitSave"), true, TEXT("저장 중에 게임을 종료하면 최신 데이터가 저장되지 않을 수 있습니다."));
	}
	if (UGameInstance* Instance = GetGameInstance())
	{
		if (UPDGameFlowSubsystem* Flow = Instance->GetSubsystem<UPDGameFlowSubsystem>())
		{
			Flow->BeginApprovedMainMenuReturn();
		}
	}
}

void APDPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	if (!IsLocalPlayerController())
	{
		return;
	}

	if (!ensureMsgf(DefaultMappingContext && MoveAction && LookAction && JumpAction && SprintAction && InteractAction && AttackAction && ReloadAction,
		TEXT("PD player input setup is incomplete. Configure every input asset on the PlayerController class defaults.")))
	{
		return;
	}

	UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(InputComponent);
	if (!ensureMsgf(EnhancedInputComponent, TEXT("PADO requires an Enhanced Input component.")))
	{
		return;
	}

	AddDefaultMappingContext();

	EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ThisClass::HandleMove);
	EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &ThisClass::HandleLook);
	EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &ThisClass::HandleJumpStarted);
	EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &ThisClass::HandleJumpCompleted);
	EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Canceled, this, &ThisClass::HandleJumpCompleted);

	// 누르는 동안 유지하는 의도는 Triggered의 값으로 켜고 끝나면 끈다. 눌림·뗌 트리거가
	// 함께 붙은 입력은 뗄 때도 Triggered가 오므로 값을 그대로 넘긴다.
	EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Triggered, this, &ThisClass::HandleSprint);
	EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Completed, this, &ThisClass::HandleSprintCompleted);
	EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Canceled, this, &ThisClass::HandleSprintCompleted);

	EnhancedInputComponent->BindAction(InteractAction, ETriggerEvent::Started, this, &ThisClass::HandleInteract);
    EnhancedInputComponent->BindAction(InteractAction, ETriggerEvent::Completed, this, &ThisClass::HandleInteractReleased);
    EnhancedInputComponent->BindAction(InteractAction, ETriggerEvent::Canceled, this, &ThisClass::HandleInteractReleased);
	EnhancedInputComponent->BindAction(AttackAction, ETriggerEvent::Started, this, &ThisClass::HandleAttackStarted);
	EnhancedInputComponent->BindAction(AttackAction, ETriggerEvent::Completed, this, &ThisClass::HandleAttackCompleted);
	EnhancedInputComponent->BindAction(AttackAction, ETriggerEvent::Canceled, this, &ThisClass::HandleAttackCompleted);
	EnhancedInputComponent->BindAction(ReloadAction, ETriggerEvent::Started, this, &ThisClass::HandleReload);
	if (FlashlightAction)
	{
		EnhancedInputComponent->BindAction(FlashlightAction, ETriggerEvent::Started, this, &ThisClass::HandleFlashlight);
	}
	SetupIndoorCameraToggle(*EnhancedInputComponent);

	// 이하 선택 입력이다. 에셋을 지정하지 않으면 바인딩만 건너뛴다.
	if (GamepadLookAction)
	{
		EnhancedInputComponent->BindAction(GamepadLookAction, ETriggerEvent::Triggered, this, &ThisClass::HandleGamepadLook);
	}

	if (WalkAction)
	{
		EnhancedInputComponent->BindAction(WalkAction, ETriggerEvent::Triggered, this, &ThisClass::HandleWalk);
		EnhancedInputComponent->BindAction(WalkAction, ETriggerEvent::Completed, this, &ThisClass::HandleWalkCompleted);
		EnhancedInputComponent->BindAction(WalkAction, ETriggerEvent::Canceled, this, &ThisClass::HandleWalkCompleted);
	}

	if (CrouchAction)
	{
		// One physical press toggles the native crouch intent. Holding/releasing does not change it.
		EnhancedInputComponent->BindAction(CrouchAction, ETriggerEvent::Started, this, &ThisClass::HandleCrouch);
	}

	if (DropAction)
	{
		EnhancedInputComponent->BindAction(DropAction, ETriggerEvent::Started, this, &ThisClass::HandleDrop);
	}

	if (AimHoldAction)
	{
		// Hold 트리거는 임계 시간을 넘긴 뒤부터 Triggered를 반복한다. 진입은 멱등이다.
		EnhancedInputComponent->BindAction(AimHoldAction, ETriggerEvent::Triggered, this, &ThisClass::HandleAimHoldTriggered);
		EnhancedInputComponent->BindAction(AimHoldAction, ETriggerEvent::Completed, this, &ThisClass::HandleAimHoldCompleted);
		EnhancedInputComponent->BindAction(AimHoldAction, ETriggerEvent::Canceled, this, &ThisClass::HandleAimHoldCompleted);
	}

	if (AimToggleAction)
	{
		EnhancedInputComponent->BindAction(AimToggleAction, ETriggerEvent::Triggered, this, &ThisClass::HandleAimToggle);
	}

	if (EquipmentSlot1Action)
	{
		EnhancedInputComponent->BindAction(EquipmentSlot1Action, ETriggerEvent::Started, this, &ThisClass::HandleEquipmentSlot1);
	}

	if (EquipmentSlot2Action)
	{
		EnhancedInputComponent->BindAction(EquipmentSlot2Action, ETriggerEvent::Started, this, &ThisClass::HandleEquipmentSlot2);
	}

	if (InventoryToggleAction)
	{
		EnhancedInputComponent->BindAction(InventoryToggleAction, ETriggerEvent::Started, this, &ThisClass::HandleInventoryToggle);
	}

	for (int32 Quickslot = 0; Quickslot < QuickslotActions.Num(); ++Quickslot)
	{
		if (QuickslotActions[Quickslot])
		{
			EnhancedInputComponent->BindAction(QuickslotActions[Quickslot], ETriggerEvent::Started, this, &ThisClass::HandleQuickslot, Quickslot);
		}
	}

	if (TeammateUseAction)
	{
		EnhancedInputComponent->BindAction(TeammateUseAction, ETriggerEvent::Started, this, &ThisClass::HandleTeammateUse);
	}

	if (CharacterAbilityAction)
	{
		EnhancedInputComponent->BindAction(CharacterAbilityAction, ETriggerEvent::Started, this, &ThisClass::HandleCharacterAbilityPressed);
		EnhancedInputComponent->BindAction(CharacterAbilityAction, ETriggerEvent::Completed, this, &ThisClass::HandleCharacterAbilityReleased);
		EnhancedInputComponent->BindAction(CharacterAbilityAction, ETriggerEvent::Canceled, this, &ThisClass::HandleCharacterAbilityReleased);
	}
}

void APDPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearRaidExtractionCinematic();
	GetWorldTimerManager().ClearTimer(QuestProgressSaveTimer);
	GetWorldTimerManager().ClearTimer(RegionPreparationTimer);
	ServerRegionPreparationId.Invalidate();
	LocalRegionAssetRequestId.Invalidate();
	GetWorldTimerManager().ClearTimer(ProfileInitializationFailureTimer);
	GetWorldTimerManager().ClearTimer(NPCFileStateReportTimer);
	if (NPCServices)
	{
		NPCServices->OnProgressCommitted.Remove(NPCProgressCommittedHandle);
		NPCProgressCommittedHandle.Reset();
		NPCServices->AbortProgressRestore(NPCServices->GetPersistenceContext());
	}
	NPCProfileSubsystem.Reset();
	UnbindProfileCallbacks();
	RemoveDefaultMappingContext();
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = IndoorCameraMappingContext
		? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()) : nullptr)
	{
		Subsystem->RemoveMappingContext(IndoorCameraMappingContext);
	}
	Super::EndPlay(EndPlayReason);
}

void APDPlayerController::ClientPrepareRegionAssets_Implementation(const FGuid PreparationId, const FName RegionId)
{
	if (!IsLocalController() || !PreparationId.IsValid() || !GetWorld()) { return; }
	FName ResolvedRegion;
	FString Error;
	UPDGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (!Flow || !GetDefault<UPDGameFlowSettings>()->ResolveWorldRegion(GetWorld(), RegionId, ResolvedRegion, Error))
	{
		ServerRegionAssetsPrepared(PreparationId, false, Error.IsEmpty() ? TEXT("지역 로딩 서브시스템이 없습니다.") : Error);
		return;
	}
	GetWorldTimerManager().ClearTimer(RegionPreparationTimer);
	ServerRegionPreparationId = PreparationId;
	RegionPreparationWorld = GetWorld();
	LocalRegionAssetRequestId = Flow->PrepareRegionAssets(GetWorld(), ResolvedRegion);
	GetWorldTimerManager().SetTimer(RegionPreparationTimer, this, &ThisClass::PollRegionAssetPreparation, 0.1f, true);
	PollRegionAssetPreparation();
}

void APDPlayerController::PollRegionAssetPreparation()
{
	if (!IsLocalController() || RegionPreparationWorld != GetWorld() || !ServerRegionPreparationId.IsValid())
	{
		GetWorldTimerManager().ClearTimer(RegionPreparationTimer);
		return;
	}
	const UPDGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	bool bComplete = false, bSuccess = false;
	FString Error;
	const bool bKnown = Flow && Flow->GetRegionAssetPreparation(LocalRegionAssetRequestId, bComplete, bSuccess, Error);
	if (bKnown && !bComplete) { return; }
	GetWorldTimerManager().ClearTimer(RegionPreparationTimer);
	const FGuid PreparationId = ServerRegionPreparationId;
	ServerRegionPreparationId.Invalidate();
	ServerRegionAssetsPrepared(PreparationId, bKnown && bSuccess, bKnown ? Error : TEXT("지역 자원 준비 요청이 취소되거나 무효화됐습니다."));
}

void APDPlayerController::ServerRegionAssetsPrepared_Implementation(const FGuid PreparationId, const bool bSuccess, const FString& Error)
{
	if (APDRaidGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDRaidGameMode>() : nullptr)
	{
		Mode->NotifyRegionAssetsPrepared(this, PreparationId, bSuccess, Error.Left(512));
	}
}

void APDPlayerController::ClientRegionPreparationFailed_Implementation(const FString& Error, const bool bTimedOut)
{
	GetWorldTimerManager().ClearTimer(RegionPreparationTimer);
	ServerRegionPreparationId.Invalidate();
	if (UPDGameFlowSubsystem* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPDGameFlowSubsystem>() : nullptr)
	{
		Flow->CancelRegionAssetPreparation();
		Flow->PublishFailure(bTimedOut ? EPDSessionResultCode::RegionAssetLoadTimeout : EPDSessionResultCode::RegionAssetLoadFailed,
			Error, EPDSessionOperation::TravelToRaid);
	}
}

void APDPlayerController::AddDefaultMappingContext()
{
	if (bDefaultMappingContextAdded || !DefaultMappingContext)
	{
		return;
	}

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!LocalPlayer)
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer))
	{
		Subsystem->AddMappingContext(DefaultMappingContext, DefaultMappingPriority);
		bDefaultMappingContextAdded = true;
	}
}

void APDPlayerController::RemoveDefaultMappingContext()
{
	if (!bDefaultMappingContextAdded || !DefaultMappingContext)
	{
		return;
	}

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!LocalPlayer)
	{
		bDefaultMappingContextAdded = false;
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer))
	{
		Subsystem->RemoveMappingContext(DefaultMappingContext);
	}

	bDefaultMappingContextAdded = false;
}

ATPSCharacterBase* APDPlayerController::GetTPSCharacter() const
{
	return Cast<ATPSCharacterBase>(GetPawn());
}

void APDPlayerController::HandleMove(const FInputActionValue& Value)
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->Move(Value.Get<FVector2D>());
	}
}

void APDPlayerController::HandleLook(const FInputActionValue& Value)
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		FVector2D LookInput = Value.Get<FVector2D>();
		if (const UPDGameUserSettings* Settings = UPDGameUserSettings::Get())
		{
			float Sensitivity = Settings->GetMouseSensitivity();
			const EPDAimState AimState = ControlledCharacter->GetAimState();
			if (AimState == EPDAimState::Shouldered || AimState == EPDAimState::Aiming)
			{
				Sensitivity *= Settings->GetAimSensitivity();
			}
			// 배율 조준경으로 확대한 만큼 시점 회전을 느리게 한다(확대 없으면 1).
			if (const UPDFirstPersonAimComponent* FirstPerson = ControlledCharacter->GetFirstPersonAimComponent())
			{
				Sensitivity *= FirstPerson->GetLookSensitivityScale();
			}
			LookInput *= Sensitivity;
			if (Settings->IsMouseYInverted())
			{
				LookInput.Y = -LookInput.Y;
			}
		}
		ControlledCharacter->Look(LookInput);
	}
}

void APDPlayerController::HandleGamepadLook(const FInputActionValue& Value)
{
	const UWorld* World = GetWorld();
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter(); ControlledCharacter && World)
	{
		ControlledCharacter->Look(Value.Get<FVector2D>() * GamepadLookRate * World->GetDeltaSeconds());
	}
}

void APDPlayerController::HandleJumpStarted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		UPDTraversalComponent* Traversal = ControlledCharacter->FindComponentByClass<UPDTraversalComponent>();
		if (!Traversal || !Traversal->TryTraversalOrConsumeJump()) ControlledCharacter->Jump();
	}
}

void APDPlayerController::HandleJumpCompleted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		if (UPDTraversalComponent* Traversal = ControlledCharacter->FindComponentByClass<UPDTraversalComponent>()) Traversal->ReleaseJump();
		ControlledCharacter->StopJumping();
	}
}

void APDPlayerController::HandleSprint(const FInputActionValue& Value)
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->SetSprintIntent(Value.Get<bool>());
	}
}

void APDPlayerController::HandleSprintCompleted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->SetSprintIntent(false);
	}
}

void APDPlayerController::HandleWalk(const FInputActionValue& Value)
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->SetWalkIntent(Value.Get<bool>());
	}
}

void APDPlayerController::HandleWalkCompleted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->SetWalkIntent(false);
	}
}

void APDPlayerController::HandleCrouch()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		// Intent survives traversal's temporary standing capsule and a blocked uncrouch.
		ControlledCharacter->SetCrouchIntent(!ControlledCharacter->GetTPSMovement()->bWantsToCrouch);
	}
}

void APDPlayerController::HandleInteract()
{
	OnInteractRequested.Broadcast();

	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->Interact();
	}
}

bool APDPlayerController::IsRaidSpectating() const
{
	return IsInState(NAME_Spectating) && GetWorld() && GetWorld()->GetGameState<APDRaidGameState>();
}

void APDPlayerController::HandleAttackStarted()
{
	if (IsRaidSpectating())
	{
		/** 기본 좌클릭은 관전 중 다음 동료 선택으로만 사용합니다. 엔진 RPC는 서버 CanSpectate 검사를 거칩니다. */
		const UPDUISubsystem* UI = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UPDUISubsystem>() : nullptr;
		if (!UI || UI->CanSwitchRaidSpectatorTarget()) ServerViewNextPlayer();
		return;
	}

	OnAttackRequested.Broadcast();

	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->StartAttacking();
	}
}

void APDPlayerController::HandleAttackCompleted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->StopAttacking();
	}
}

void APDPlayerController::HandleReload()
{
	OnReloadRequested.Broadcast();

	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->ReloadHeldItem();
	}
}

void APDPlayerController::HandleFlashlight()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->ToggleFlashlight();
	}
}

void APDPlayerController::HandleToggleIndoorCamera()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->ToggleIndoorCamera();
	}
}

void APDPlayerController::SetupIndoorCameraToggle(UEnhancedInputComponent& EnhancedInputComponent)
{
#if !UE_BUILD_SHIPPING
	UEnhancedInputLocalPlayerSubsystem* Subsystem =
		ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer());
	if (!Subsystem)
	{
		return;
	}
	if (!IndoorCameraMappingContext)
	{
		IndoorCameraAction = NewObject<UInputAction>(this, NAME_None, RF_Transient);
		IndoorCameraAction->ValueType = EInputActionValueType::Boolean;
		IndoorCameraMappingContext = NewObject<UInputMappingContext>(this, NAME_None, RF_Transient);
		IndoorCameraMappingContext->MapKey(IndoorCameraAction, EKeys::Z);
	}
	Subsystem->AddMappingContext(IndoorCameraMappingContext, DefaultMappingPriority);
	EnhancedInputComponent.BindAction(IndoorCameraAction, ETriggerEvent::Started, this, &ThisClass::HandleToggleIndoorCamera);
#endif
}

void APDPlayerController::HandleDrop()
{
	OnDropRequested.Broadcast();

	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->DropHeldItem();
	}
}

void APDPlayerController::HandleAimHoldTriggered()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->StartShouldering();
	}
}

void APDPlayerController::HandleAimHoldCompleted()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->StopShouldering();
	}
}

void APDPlayerController::HandleAimToggle()
{
	if (IsRaidSpectating())
	{
		/** 기본 우클릭 탭은 관전 중 이전 동료 선택으로만 사용합니다. */
		const UPDUISubsystem* UI = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UPDUISubsystem>() : nullptr;
		if (!UI || UI->CanSwitchRaidSpectatorTarget()) ServerViewPrevPlayer();
		return;
	}

	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->ToggleAiming();
	}
}

void APDPlayerController::HandleEquipmentSlot1()
{
	InventoryCommands->SelectEquipmentSlot(0);
}

void APDPlayerController::HandleEquipmentSlot2()
{
	InventoryCommands->SelectEquipmentSlot(1);
}

void APDPlayerController::HandleQuickslot(int32 Quickslot)
{
	InventoryCommands->SelectQuickslot(Quickslot);
}

void APDPlayerController::HandleTeammateUse()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->UseHeldItemOnTeammate();
	}
}

void APDPlayerController::HandleCharacterAbilityPressed()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->PressCharacterAbility();
	}
}

void APDPlayerController::HandleCharacterAbilityReleased()
{
	if (ATPSCharacterBase* ControlledCharacter = GetTPSCharacter())
	{
		ControlledCharacter->ReleaseCharacterAbility();
	}
}

void APDPlayerController::HandleInventoryToggle()
{
	if (UCommonActivatableWidget* OpenScreen = InventoryScreen.Get(); OpenScreen && OpenScreen->IsActivated())
	{
		OpenScreen->DeactivateWidget();
		return;
	}

	OpenInventoryScreen();
}

void APDPlayerController::RequestToggleInventory()
{
	HandleInventoryToggle();
}

void APDPlayerController::HandleOpenedContainerChanged()
{
	const UCommonActivatableWidget* OpenScreen = InventoryScreen.Get();
	const bool bExternalOpen = InventoryCommands->GetOpenedContainer() || InventoryCommands->IsStashOpen();
	if (bExternalOpen && !(OpenScreen && OpenScreen->IsActivated()))
	{
		OpenInventoryScreen();
	}
}

void APDPlayerController::RequestOpenInventoryOverlay()
{
	if (auto* Screen = InventoryScreen.Get(); Screen && Screen->IsActivated()) return;
	OpenInventoryScreen(true);
}

void APDPlayerController::OpenInventoryScreen(bool bOverMenu)
{
    if (GetTPSCharacter() && !GetTPSCharacter()->IsAlive()) return;
	const TSubclassOf<UPDInventoryScreenWidget> ScreenClass = GetDefault<UPDInventoryUISettings>()->InventoryScreenClass.LoadSynchronous();
	UPDUISubsystem* UISubsystem = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (!ScreenClass || !UISubsystem)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Cannot open the inventory: the screen class is not set (Project Settings > Game > PADO Inventory UI) or the UI subsystem is missing."));
		return;
	}

	// 화면을 열면 진행 중인 시간 행동(재장전, 회복품 사용)은 끝난다.
	InventoryCommands->NotifyInventoryOpened();
	InventoryScreen = UISubsystem->PushWidgetToLayer(bOverMenu ? EPDUILayer::Overlay : EPDUILayer::GameMenu, ScreenClass);
}

void APDPlayerController::HandleInteractReleased()
{
    if (ATPSCharacterBase* Body = GetTPSCharacter())
    {
        Body->GetInteractionComponent()->ReleaseInteract();
    }
}

void APDPlayerController::CloseInventoryForIncapacitation()
{
    if (UCommonActivatableWidget* Screen = InventoryScreen.Get(); Screen && Screen->IsActivated())
    {
        Screen->DeactivateWidget();
    }
}
