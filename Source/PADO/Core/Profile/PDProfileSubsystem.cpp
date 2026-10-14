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

bool UPDProfileSubsystem::CanSelectProfile(FString& OutError) const
{
	OutError.Reset();
	if (IsBusy() || IsDirty() || BoundSessionId.IsValid())
	{
		OutError = TEXT("세션 바인딩, 진행 작업과 미저장 변경을 완료한 뒤 슬롯을 선택해야 합니다.");
		return false;
	}
	return true;
}

bool UPDProfileSubsystem::CreateProfile(const FString& OwnerId, const FString& SlotId, FString& OutError)
{
	FString SlotName;
	if (!CanSelectProfile(OutError))
	{
		return false;
	}
	if (!MakeSlotName(OwnerId, SlotId, SlotName))
	{
		OutError = TEXT("계정 ID 또는 슬롯 ID 형식이 올바르지 않습니다.");
		return false;
	}
	if (UGameplayStatics::DoesSaveGameExist(SlotName, PDProfileStorage::UserIndex))
	{
		OutError = TEXT("이미 저장 파일이 존재합니다. 기존 슬롯을 로드해야 합니다.");
		return false;
	}
	SelectedSlotName = SlotName;
	SelectedOwnerId = OwnerId;
	Profile = FPDProfileData();
	Profile.ProfileId = FGuid::NewGuid();
	Profile.ProfileRevision = 1;
	LastSavedRevision = 0;
	bHasProfile = true;
	bRecoveredUnfinishedRaid = false;
	return true;
}

bool UPDProfileSubsystem::RequestLoadProfile(const FString& OwnerId, const FString& SlotId, FString& OutError)
{
	FString SlotName;
	if (!CanSelectProfile(OutError))
	{
		return false;
	}
	if (!MakeSlotName(OwnerId, SlotId, SlotName))
	{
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
	bLoading = false;
	const UPDProfileSaveGame* Save = Cast<UPDProfileSaveGame>(Loaded);
	FString Error;
	if (!Save)
	{
		Error = TEXT("저장 파일이 없거나 읽을 수 없는 형식입니다. 파일을 자동으로 덮어쓰지 않습니다.");
	}
	else if (Save->SaveVersion < UPDProfileSaveGame::MinimumSupportedSaveVersion
		|| Save->SaveVersion > UPDProfileSaveGame::CurrentSaveVersion || Save->OwnerId != ExpectedOwnerId
		|| !Save->Profile.ProfileId.IsValid() || Save->Profile.ProfileRevision <= 0
		|| (Save->SaveVersion >= 2 && Save->Profile.ActiveRaidId.IsValid() && Save->Profile.ProfileRevision == MAX_int64)
		|| (Save->Profile.bHasItemSnapshot && Save->Profile.Items.Version != FPDPersonalItemSnapshot::CurrentVersion))
		|| (Save->Profile.bHasItemSnapshot && !FPDPersonalItemSnapshot::IsSupportedVersion(Save->Profile.Items.Version)))
	{
		Error = TEXT("저장 버전, 소유 계정 또는 프로필 정보가 올바르지 않습니다.");
	}
	else
	{
		SelectedSlotName = SlotName;
		SelectedOwnerId = ExpectedOwnerId;
		Profile = Save->Profile;
		if (Save->SaveVersion == 1)
		{
			/** 구버전에는 출격 기록이 없었습니다. 추가 필드의 기본값을 명시적으로 적용합니다. */
			Profile.ActiveRaidId.Invalidate();
			Profile.ResolvedRaidId.Invalidate();
		}
		LastSavedRevision = Profile.ProfileRevision;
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
			UE_LOG(LogPDSession, Warning, TEXT("PD.Profile.RaidRecovery: unresolved raid=%s. Carried items removed; stash preserved."), *Profile.ResolvedRaidId.ToString());
		}
	}
	/** 아이템 카탈로그에 따른 내용 검증은 서버 적용 시 기존 ValidateSnapshot API로 수행합니다. */
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Load: Success=%d Slot=%s Error=%s"), Error.IsEmpty(), *SlotName, *Error);
	if (Error.IsEmpty() && bRecoveredUnfinishedRaid)
	{
		/** 재저장 실패에도 파일의 기존 미완료 기록이 다음 로드에서 같은 손실 규칙을 다시 적용합니다. */
		FString SaveError;
		if (RequestSave(SaveError, true) == 0)
		{
			UE_LOG(LogPDSession, Error, TEXT("PD.Profile.RaidRecovery: save request failed: %s"), *SaveError);
		}
	}
	OnLoadComplete.Broadcast(Error.IsEmpty(), Error);
}

bool UPDProfileSubsystem::CommitConfirmedItems(const FPDPersonalItemSnapshot& Snapshot, const UPDInventoryComponent* Validator, FString& OutError)
{
	OutError.Reset();
	if (!bHasProfile || bLoading || !Validator)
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
	if (!bHasProfile || !SessionId.IsValid() || (BoundSessionId.IsValid() && BoundSessionId != SessionId))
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
	if (Checkpoint.ResultId == LastCheckpointId && Checkpoint.Sequence == LastCheckpointSequence)
	{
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
	if (!CommitConfirmedItems(Checkpoint.Items, Validator, OutError))
	{
		return false;
	}
	Profile.ActiveRaidId = Checkpoint.ActiveRaidId;
	Profile.ResolvedRaidId = Checkpoint.ResolvedRaidId;
	LastCheckpointId = Checkpoint.ResultId;
	LastCheckpointSequence = Checkpoint.Sequence;
	return true;
}

int64 UPDProfileSubsystem::RequestSave(FString& OutError, const bool bRetryOnFailure)
{
	OutError.Reset();
	if (bDeinitializing || !bHasProfile || bLoading || NextRequestId == MAX_int64 || PendingSaves.Num() >= PDProfileStorage::MaxPendingSaves)
	{
		OutError = TEXT("프로필이 없거나 로드 중이거나 저장 요청 한도에 도달했습니다.");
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
	if (PendingSaves.Num() == 1 && !bDispatchingResults)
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
	if (bSuccess)
	{
		LastSavedRevision = Result.ProfileRevision;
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
			Cancellation.Error = TEXT("이전 저장 실패로 대기 요청이 취소되었습니다. 최신 캐시를 다시 저장해 주세요.");
			Cancelled.Add(Cancellation);
		}
		PendingSaves.Reset();
		PendingRequestIds.Reset();
		/** 완료 이벤트 구독자가 대기 상태를 즉시 읽을 수 있도록 통지 전에 예약합니다. */
		ScheduleSaveRetry();
		OnSaveComplete.Broadcast(Result);
		for (const FPDProfileSaveResult& Cancellation : Cancelled)
		{
			OnSaveComplete.Broadcast(Cancellation);
		}
	}
	else
	{
		/** 이전 사본만 저장된 동안 최신 캐시가 바뀌었다면 남은 확정 상태도 다시 저장합니다. */
		ScheduleSaveRetry();
		OnSaveComplete.Broadcast(Result);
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
