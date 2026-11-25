#include "Core/Profile/PDProfileSubsystem.h"

#include "Core/Profile/PDProfileSaveGame.h"
#include "Inventory/PDInventoryComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/SecureHash.h"
#include "PADO.h"

namespace PDProfileStorage
{
	/** PC에서는 사용자 인덱스 대신 계정 ID가 포함된 슬롯 이름으로 소유자를 구분합니다. */
	constexpr int32 UserIndex = 0;
	constexpr int32 MaxSlotIdLength = 32;
	constexpr int32 MaxPendingSaves = 64;
	/** 최초 실패 뒤의 자동 재시도 간격입니다. 계속 실패하면 수동 재시도를 기다립니다. */
	constexpr float SaveRetryDelays[] = {2.0f, 5.0f, 10.0f};
}

void UPDProfileSubsystem::Deinitialize()
{
	bDeinitializing = true;
	FTSTicker::RemoveTicker(SlotOperationTicker);
	SlotOperationTicker.Reset();
	ActiveSlotOperation = FPDProfileOperationResult();
	bRetryFailedSaves = false;
	CancelSaveRetry();
	Super::Deinitialize();
}

bool UPDProfileSubsystem::MakeSlotName(const FString& OwnerId, const FString& SlotId, FString& OutSlotName)
{
	OutSlotName.Reset();
	if (OwnerId.IsEmpty() || OwnerId != OwnerId.TrimStartAndEnd() || SlotId.IsEmpty() || SlotId.Len() > PDProfileStorage::MaxSlotIdLength)
	{
		return false;
	}
	for (const TCHAR Character : SlotId)
	{
		if (!((Character >= TEXT('A') && Character <= TEXT('Z')) || (Character >= TEXT('a') && Character <= TEXT('z'))
			|| (Character >= TEXT('0') && Character <= TEXT('9')) || Character == TEXT('_') || Character == TEXT('-')))
		{
			return false;
		}
	}
	/** 해시는 파일 이름 구분용이며, 저장 파일의 위변조 방지 수단이 아닙니다. */
	OutSlotName = FString::Printf(TEXT("PADO_%s_%s"), *FMD5::HashAnsiString(*OwnerId), *SlotId.ToLower());
	return true;
}

bool UPDProfileSubsystem::CanSelectProfile(FString& OutError, EPDProfileResultCode& OutCode, const bool bAllowDirty) const
{
	OutError.Reset();
	OutCode = EPDProfileResultCode::Success;
	if (bDeinitializing)
	{
		OutCode = EPDProfileResultCode::ShuttingDown;
	}
	else if (BoundSessionId.IsValid())
	{
		OutCode = EPDProfileResultCode::SessionBound;
	}
	else if (bLoading || bDispatchingResults || PendingSaves.Num() > 0 || IsSaveRetryPending() || IsSlotOperationBlockingLegacyRequests())
	{
		OutCode = EPDProfileResultCode::Busy;
	}
	else if (!bAllowDirty && IsDirty())
	{
		OutCode = EPDProfileResultCode::UnsavedChanges;
	}
	if (OutCode != EPDProfileResultCode::Success)
	{
		OutError = TEXT("세션 바인딩, 진행 작업과 미저장 변경을 완료한 뒤 슬롯을 선택해야 합니다.");
		return false;
	}
	return true;
}

bool UPDProfileSubsystem::CreateProfile(const FString& OwnerId, const FString& SlotId, FString& OutError)
{
	FString SlotName;
	if (!CanSelectProfile(OutError, LastResultCode))
	{
		return false;
	}
	if (!MakeSlotName(OwnerId, SlotId, SlotName))
	{
		LastResultCode = EPDProfileResultCode::InvalidIdentifier;
		OutError = TEXT("계정 ID 또는 슬롯 ID 형식이 올바르지 않습니다.");
		return false;
	}
	if (UGameplayStatics::DoesSaveGameExist(SlotName, PDProfileStorage::UserIndex))
	{
		LastResultCode = EPDProfileResultCode::SlotOccupied;
		OutError = TEXT("이미 저장 파일이 존재합니다. 기존 슬롯을 로드해야 합니다.");
		return false;
	}
	SelectedSlotName = SlotName;
	SelectedOwnerId = OwnerId;
	Profile = FPDProfileData();
	NPCSaveTracks.Reset();
	Profile.ProfileId = FGuid::NewGuid();
	Profile.ProfileRevision = 1;
	LastSavedRevision = 0;
	LastSavedAtUtc = FDateTime();
	bHasProfile = true;
	bRecoveredUnfinishedRaid = false;
	return true;
}

bool UPDProfileSubsystem::RequestLoadProfile(const FString& OwnerId, const FString& SlotId, FString& OutError)
{
	FString SlotName;
	if (!CanSelectProfile(OutError, LastResultCode))
	{
		return false;
	}
	if (!MakeSlotName(OwnerId, SlotId, SlotName))
	{
		LastResultCode = EPDProfileResultCode::InvalidIdentifier;
		OutError = TEXT("계정 ID 또는 슬롯 ID 형식이 올바르지 않습니다.");
		return false;
	}
	bLoading = true;
	UGameplayStatics::AsyncLoadGameFromSlot(SlotName, PDProfileStorage::UserIndex,
		FAsyncLoadGameFromSlotDelegate::CreateUObject(this, &ThisClass::HandleLoadComplete, OwnerId));
	return true;
}

void UPDProfileSubsystem::HandleLoadComplete(const FString& SlotName, int32 UserIndex, USaveGame* Loaded, FString ExpectedOwnerId)
{
	if (bDeinitializing)
	{
		return;
	}
	bLoading = false;
	const UPDProfileSaveGame* Save = Cast<UPDProfileSaveGame>(Loaded);
	FString Error;
	EPDProfileResultCode Code = ValidateProfileFile(Loaded, ExpectedOwnerId);
	if (ActiveSlotOperation.Operation == EPDProfileOperation::LoadSlot && !IsSlotOperationAccountCurrent())
	{
		Code = EPDProfileResultCode::AccountChanged;
	}
	LastResultCode = Code;
	if (Code != EPDProfileResultCode::Success)
	{
		Error = DescribeResult(Code);
	}
	else
	{
		SelectedSlotName = SlotName;
		SelectedOwnerId = ExpectedOwnerId;
		Profile = Save->Profile;
		NPCSaveTracks.Reset();
		LastSavedRevision = Profile.ProfileRevision;
		LastSavedAtUtc = Save->LastSavedAtUtc;
		bHasProfile = true;
		bRecoveredUnfinishedRaid = false;
		if (Profile.ActiveRaidId.IsValid())
		{
			/** 파일을 읽은 직후 정리하여 거점 구성·프로필 제출에 출격 전 휴대품이 다시 노출되지 않게 합니다. */
			Profile.Items = MakeFailedRaidSnapshot(Profile.Items);
			Profile.bHasItemSnapshot = true;
			Profile.ResolvedRaidId = Profile.ActiveRaidId;
			Profile.ActiveRaidId.Invalidate();
			++Profile.ProfileRevision;
			bRecoveredUnfinishedRaid = true;
			UE_LOG(LogPDSession, Warning, TEXT("PD.Profile.RaidRecovery: unresolved raid=%s. General carried items removed; stash and saved safe pocket preserved (SafePocket=%d)."),
				*Profile.ResolvedRaidId.ToString(), Profile.Items.SafePocket.Num());
		}
	}
	/** 아이템 카탈로그에 따른 내용 검증은 서버 적용 시 기존 ValidateSnapshot API로 수행합니다. */
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Load: Success=%d Slot=%s Error=%s"), Error.IsEmpty(), *SlotName, *Error);
	if (Error.IsEmpty() && bRecoveredUnfinishedRaid)
	{
		/** 재저장 실패에도 파일의 기존 미완료 기록이 다음 로드에서 같은 손실 규칙을 다시 적용합니다. */
		FString SaveError;
		/** 실제 로드의 미완료 출격 복구 저장은 해당 UI 로드 요청 내부 작업입니다. */
		TGuardValue<bool> Executing(bExecutingSlotOperation, true);
		if (RequestSave(SaveError, true) == 0)
		{
			UE_LOG(LogPDSession, Error, TEXT("PD.Profile.RaidRecovery: save request failed: %s"), *SaveError);
		}
	}
	OnLoadComplete.Broadcast(Error.IsEmpty(), Error);
	CompleteSlotLoad(Code, Error);
}

bool UPDProfileSubsystem::CommitConfirmedItems(const FPDPersonalItemSnapshot& Snapshot, const UPDInventoryComponent* Validator, FString& OutError)
{
	OutError.Reset();
	if (!bHasProfile || bLoading || IsSlotOperationBlockingLegacyRequests() || !Validator)
	{
		OutError = TEXT("로드된 개인 프로필과 아이템 검증 컴포넌트가 필요합니다.");
		return false;
	}
	if (!Validator->ValidateSnapshot(Snapshot, OutError))
	{
		return false;
	}
	if (Profile.ProfileRevision == MAX_int64)
	{
		OutError = TEXT("프로필 변경 버전의 한도에 도달했습니다.");
		return false;
	}
	Profile.Items = Snapshot;
	Profile.bHasItemSnapshot = true;
	++Profile.ProfileRevision;
	return true;
}

bool UPDProfileSubsystem::BindSession(const FGuid& SessionId, FString& OutError)
{
	OutError.Reset();
	if (!bHasProfile || IsSlotOperationBlockingLegacyRequests() || !SessionId.IsValid() || (BoundSessionId.IsValid() && BoundSessionId != SessionId))
	{
		OutError = TEXT("선택한 프로필이 없거나 다른 세션에 바인딩되어 있습니다.");
		return false;
	}
	BoundSessionId = SessionId;
	return true;
}

FPDPersonalItemSnapshot UPDProfileSubsystem::MakeFailedRaidSnapshot(const FPDPersonalItemSnapshot& CurrentSnapshot)
{
	FPDPersonalItemSnapshot FailedSnapshot = CurrentSnapshot;
	/** 창고와 안전주머니는 전달받은 확정 사본 그대로 보존하며 출격 전 내용으로 되돌리지 않습니다. */
	FailedSnapshot.Inventory.Reset();
	FailedSnapshot.Equipment.Reset();
	FailedSnapshot.Quickslots.Reset();
	return FailedSnapshot;
}

bool UPDProfileSubsystem::CommitDisconnectedRaidLoss(FString& OutError)
{
	OutError.Reset();
	if (!bHasProfile || bLoading || !BoundSessionId.IsValid() || Profile.ProfileRevision == MAX_int64)
	{
		OutError = TEXT("레이드 손실을 반영할 현재 세션의 개인 프로필이 없습니다.");
		return false;
	}
	/** 월드가 정리 중이어도 캐시의 기존 창고를 보존합니다. 전투·미확정 전리품을 로컬에서 채택하지 않습니다. */
	Profile.Items = MakeFailedRaidSnapshot(Profile.Items);
	Profile.bHasItemSnapshot = true;
	if (Profile.ActiveRaidId.IsValid())
	{
		Profile.ResolvedRaidId = Profile.ActiveRaidId;
		Profile.ActiveRaidId.Invalidate();
	}
	++Profile.ProfileRevision;
	return true;
}

bool UPDProfileSubsystem::CancelRaidBeforeStart(FString& OutError)
{
	OutError.Reset();
	if (!bHasProfile || bLoading || !BoundSessionId.IsValid() || Profile.ProfileRevision == MAX_int64)
	{
		OutError = TEXT("시작 전 출격을 취소할 세션 프로필이 없습니다.");
		return false;
	}
	if (Profile.ActiveRaidId.IsValid())
	{
		Profile.ResolvedRaidId = Profile.ActiveRaidId;
		Profile.ActiveRaidId.Invalidate();
		++Profile.ProfileRevision;
	}
	return true;
}

void UPDProfileSubsystem::ReleaseSessionBinding()
{
	BoundSessionId.Invalidate();
	LastCheckpointId.Invalidate();
	LastCheckpointSequence = 0;
}

bool UPDProfileSubsystem::CommitCheckpoint(const FPDProfileCheckpoint& Checkpoint, const UPDInventoryComponent* Validator, FString& OutError)
{
	OutError.Reset();
	if (!bHasProfile || Checkpoint.ProfileId != Profile.ProfileId || !BoundSessionId.IsValid()
		|| Checkpoint.SessionId != BoundSessionId || !Checkpoint.ResultId.IsValid() || Checkpoint.Sequence <= 0)
	{
		OutError = TEXT("현재 프로필과 세션에 해당하는 저장 결과가 아닙니다.");
		return false;
	}
	if (!ValidateNPCReceipts(Checkpoint.SessionId, Checkpoint.NPCReceipts, Checkpoint.NPCProgress.Revision))
	{
		OutError = TEXT("저장 사본의 NPC 접수 목록이 현재 프로필 또는 진행과 일치하지 않습니다.");
		return false;
	}
	if (Checkpoint.ResultId == LastCheckpointId && Checkpoint.Sequence == LastCheckpointSequence)
	{
		IncludeNPCReceipts(Checkpoint);
		return true;
	}
	if (Checkpoint.Sequence <= LastCheckpointSequence)
	{
		OutError = TEXT("이미 처리한 결과보다 오래된 저장 결과입니다.");
		return false;
	}
	if (Profile.ActiveRaidId.IsValid() && Profile.ActiveRaidId != Checkpoint.ActiveRaidId
		&& Profile.ActiveRaidId != Checkpoint.ResolvedRaidId)
	{
		OutError = TEXT("현재 출격을 확정하지 않은 결과가 출격 기록을 해제하거나 교체할 수 없습니다.");
		return false;
	}
	/** 진행 검증을 먼저 끝내서 잘못된 진행 결과가 물품만 부분 적용되지 않게 합니다. */
	if (!FPDProfileData::ValidatePersistentProgress(Checkpoint.NPCProgress, Checkpoint.LastSelectedAbility, OutError))
	{
		return false;
	}
	if (Checkpoint.NPCProgress.Revision < Profile.NPCProgress.Revision)
	{
		OutError = TEXT("현재 개인 진행보다 오래된 NPC 결과는 적용할 수 없습니다.");
		return false;
	}
	if (!CommitConfirmedItems(Checkpoint.Items, Validator, OutError))
	{
		return false;
	}
	Profile.NPCProgress = Checkpoint.NPCProgress;
	Profile.LastSelectedAbility = Checkpoint.LastSelectedAbility;
	Profile.Clothing = Checkpoint.Clothing;
	Profile.ClothingPreset = NAME_None;
	Profile.ActiveRaidId = Checkpoint.ActiveRaidId;
	Profile.ResolvedRaidId = Checkpoint.ResolvedRaidId;
	LastCheckpointId = Checkpoint.ResultId;
	LastCheckpointSequence = Checkpoint.Sequence;
	IncludeNPCReceipts(Checkpoint);
	return true;
}

int64 UPDProfileSubsystem::RequestSave(FString& OutError, const bool bRetryOnFailure)
{
	OutError.Reset();
	LastResultCode = EPDProfileResultCode::Success;
	if (bDeinitializing)
	{
		LastResultCode = EPDProfileResultCode::ShuttingDown;
	}
	else if (!bHasProfile)
	{
		LastResultCode = EPDProfileResultCode::NoProfile;
	}
	else if (bLoading || IsSlotOperationBlockingLegacyRequests())
	{
		LastResultCode = EPDProfileResultCode::Busy;
	}
	else if (NextRequestId == MAX_int64 || PendingSaves.Num() >= PDProfileStorage::MaxPendingSaves)
	{
		LastResultCode = EPDProfileResultCode::RequestLimit;
	}
	if (LastResultCode != EPDProfileResultCode::Success)
	{
		OutError = TEXT("프로필이 없거나 로드 중이거나 저장 요청 한도에 도달했습니다.");
		return 0;
	}
	if (!FPDProfileData::ValidatePersistentProgress(Profile.NPCProgress, Profile.LastSelectedAbility, OutError))
	{
		LastResultCode = EPDProfileResultCode::InvalidProfile;
		return 0;
	}
	/** 수동 저장은 대기 예약을 대체하고 종료 저장의 재시도 예산을 새로 시작합니다. */
	if (!bExecutingSaveRetry)
	{
		const bool bWasRetryPending = IsSaveRetryPending();
		CancelSaveRetry();
		if (bRetryOnFailure || bWasRetryPending)
		{
			bRetryFailedSaves = true;
			SaveRetryAttempt = 0;
		}
	}
	UPDProfileSaveGame* Save = NewObject<UPDProfileSaveGame>(this);
	Save->OwnerId = SelectedOwnerId;
	Save->Profile = Profile;
	const int64 RequestId = ++NextRequestId;
	PendingSaves.Add(Save);
	PendingRequestIds.Add(RequestId);
	const bool bStartQueue = PendingSaves.Num() == 1 && !bDispatchingResults;
	{
		/** 상태 구독자가 저장을 추가해도 최초 파일 쓰기를 누락하거나 중복 시작하지 않습니다. */
		TGuardValue<bool> Dispatching(bDispatchingResults, true);
		NotifyNPCSaveQueued(RequestId, Save->Profile);
	}
	if (bStartQueue)
	{
		BeginNextSave();
	}
	return RequestId;
}

void UPDProfileSubsystem::BeginNextSave()
{
	if (bDeinitializing || PendingSaves.IsEmpty())
	{
		return;
	}
	/** 큐 대기 시간이 아닌 이 사본의 실제 쓰기 시작 시각을 파일에 넣습니다. 성공 전에는 외부 성공 상태를 바꾸지 않습니다. */
	PendingSaves[0]->LastSavedAtUtc = FDateTime::UtcNow();
#if !UE_BUILD_SHIPPING
	if (DebugSaveFailuresRemaining > 0)
	{
		--DebugSaveFailuresRemaining;
		/** 실제 비동기 완료처럼 다음 엔진 Tick에서 실패를 전달합니다. */
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			HandleSaveComplete(SelectedSlotName, PDProfileStorage::UserIndex, false);
			return false;
		}));
		return;
	}
#endif
	UGameplayStatics::AsyncSaveGameToSlot(PendingSaves[0], SelectedSlotName, PDProfileStorage::UserIndex,
		FAsyncSaveGameToSlotDelegate::CreateUObject(this, &ThisClass::HandleSaveComplete));
}

void UPDProfileSubsystem::HandleSaveComplete(const FString& SlotName, int32 UserIndex, bool bSuccess)
{
	if (bDeinitializing || PendingSaves.IsEmpty())
	{
		return;
	}
	FPDProfileSaveResult Result;
	Result.RequestId = PendingRequestIds[0];
	Result.ProfileRevision = PendingSaves[0]->Profile.ProfileRevision;
	Result.SlotName = SlotName;
	Result.bSuccess = bSuccess;
	Result.Code = bSuccess ? EPDProfileResultCode::Success : EPDProfileResultCode::SaveFailed;
	if (bSuccess)
	{
		LastSavedRevision = Result.ProfileRevision;
		LastSavedAtUtc = PendingSaves[0]->LastSavedAtUtc;
		Result.LastSavedAtUtc = LastSavedAtUtc;
		SaveRetryAttempt = 0;
		if (!IsDirty())
		{
			CancelSaveRetry();
			bRetryFailedSaves = false;
		}
	}
	else
	{
		Result.Error = TEXT("개인 프로필 저장에 실패했습니다. 최신 캐시를 다시 저장해 주세요.");
	}
	PendingSaves.RemoveAt(0);
	PendingRequestIds.RemoveAt(0);
	bDispatchingResults = true;
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Save: Request=%lld Revision=%lld Success=%d Slot=%s Error=%s"),
		Result.RequestId, Result.ProfileRevision, bSuccess, *SlotName, *Result.Error);
	if (!bSuccess)
	{
		/** 실패 뒤 대기 요청은 취소합니다. 재시도는 최신 캐시를 새 요청으로 저장합니다. */
		TArray<FPDProfileSaveResult> Cancelled;
		for (int32 Index = 0; Index < PendingSaves.Num(); ++Index)
		{
			FPDProfileSaveResult Cancellation;
			Cancellation.RequestId = PendingRequestIds[Index];
			Cancellation.ProfileRevision = PendingSaves[Index]->Profile.ProfileRevision;
			Cancellation.SlotName = SlotName;
			Cancellation.Code = EPDProfileResultCode::Cancelled;
			Cancellation.Error = TEXT("이전 저장 실패로 대기 요청이 취소되었습니다. 최신 캐시를 다시 저장해 주세요.");
			Cancelled.Add(Cancellation);
		}
		PendingSaves.Reset();
		PendingRequestIds.Reset();
		/** 완료 이벤트 구독자가 대기 상태를 즉시 읽을 수 있도록 통지 전에 예약합니다. */
		ScheduleSaveRetry();
		NotifyNPCSaveCompleted(Result);
		OnSaveComplete.Broadcast(Result);
		CompleteSlotSave(Result);
		for (const FPDProfileSaveResult& Cancellation : Cancelled)
		{
			NotifyNPCSaveCompleted(Cancellation);
			OnSaveComplete.Broadcast(Cancellation);
		}
	}
	else
	{
		/** 이전 사본만 저장된 동안 최신 캐시가 바뀌었다면 남은 확정 상태도 다시 저장합니다. */
		ScheduleSaveRetry();
		NotifyNPCSaveCompleted(Result);
		OnSaveComplete.Broadcast(Result);
		CompleteSlotSave(Result);
	}
	bDispatchingResults = false;
	BeginNextSave();
}

void UPDProfileSubsystem::CancelSaveRetry()
{
	if (SaveRetryTicker.IsValid())
	{
		FTSTicker::RemoveTicker(SaveRetryTicker);
		SaveRetryTicker.Reset();
	}
}

void UPDProfileSubsystem::ScheduleSaveRetry()
{
	if (bDeinitializing || !bRetryFailedSaves || !IsDirty() || IsSaveRetryPending() || !PendingSaves.IsEmpty())
	{
		return;
	}
	if (SaveRetryAttempt >= UE_ARRAY_COUNT(PDProfileStorage::SaveRetryDelays))
	{
		bRetryFailedSaves = false;
		UE_LOG(LogPDSession, Warning, TEXT("PD.Profile.AutoRetry: exhausted after %d retries. Latest cache remains dirty; manual save is available."), SaveRetryAttempt);
		return;
	}
	const float Delay = PDProfileStorage::SaveRetryDelays[SaveRetryAttempt];
	SaveRetryTicker = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &ThisClass::HandleSaveRetryTick), Delay);
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.AutoRetry: scheduled Attempt=%d Delay=%.1f Revision=%lld"),
		SaveRetryAttempt + 1, Delay, Profile.ProfileRevision);
}

bool UPDProfileSubsystem::HandleSaveRetryTick(float DeltaSeconds)
{
	/** 이번 일회성 예약을 해제한 뒤 새 실패가 별도의 예약을 만들 수 있게 합니다. */
	SaveRetryTicker.Reset();
	if (bDeinitializing || !bRetryFailedSaves || !IsDirty())
	{
		return false;
	}
	if (!PendingSaves.IsEmpty() || bDispatchingResults || bLoading)
	{
		/** 수동 요청이 먼저 시작됐으면 그 결과가 다음 재시도를 결정합니다. */
		return false;
	}
	++SaveRetryAttempt;
	bExecutingSaveRetry = true;
	FString Error;
	const int64 RequestId = RequestSave(Error);
	bExecutingSaveRetry = false;
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.AutoRetry: started Attempt=%d Request=%lld Revision=%lld Error=%s"),
		SaveRetryAttempt, RequestId, Profile.ProfileRevision, *Error);
	if (RequestId == 0)
	{
		/** 요청 ID 한도 등 파일 쓰기 이전 거절은 반복 예약하지 않습니다. */
		bRetryFailedSaves = false;
	}
	return false;
}
