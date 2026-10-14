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
	else if (Save->SaveVersion != UPDProfileSaveGame::CurrentSaveVersion || Save->OwnerId != ExpectedOwnerId
		|| !Save->Profile.ProfileId.IsValid() || Save->Profile.ProfileRevision <= 0
		|| (Save->Profile.bHasItemSnapshot && !FPDPersonalItemSnapshot::IsSupportedVersion(Save->Profile.Items.Version)))
	{
		Error = TEXT("저장 버전, 소유 계정 또는 프로필 정보가 올바르지 않습니다.");
	}
	else
	{
		SelectedSlotName = SlotName;
		SelectedOwnerId = ExpectedOwnerId;
		Profile = Save->Profile;
		LastSavedRevision = Profile.ProfileRevision;
		bHasProfile = true;
	}
	/** 아이템 카탈로그에 따른 내용 검증은 서버 적용 시 기존 ValidateSnapshot API로 수행합니다. */
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Load: Success=%d Slot=%s Error=%s"), Error.IsEmpty(), *SlotName, *Error);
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
	if (!CommitConfirmedItems(Checkpoint.Items, Validator, OutError))
	{
		return false;
	}
	LastCheckpointId = Checkpoint.ResultId;
	LastCheckpointSequence = Checkpoint.Sequence;
	return true;
}

int64 UPDProfileSubsystem::RequestSave(FString& OutError)
{
	OutError.Reset();
	if (!bHasProfile || bLoading || NextRequestId == MAX_int64 || PendingSaves.Num() >= PDProfileStorage::MaxPendingSaves)
	{
		OutError = TEXT("프로필이 없거나 로드 중이거나 저장 요청 한도에 도달했습니다.");
		return 0;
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
	if (PendingSaves.IsEmpty())
	{
		return;
	}
	UGameplayStatics::AsyncSaveGameToSlot(PendingSaves[0], SelectedSlotName, PDProfileStorage::UserIndex,
		FAsyncSaveGameToSlotDelegate::CreateUObject(this, &ThisClass::HandleSaveComplete));
}

void UPDProfileSubsystem::HandleSaveComplete(const FString& SlotName, int32 UserIndex, bool bSuccess)
{
	if (PendingSaves.IsEmpty())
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
		OnSaveComplete.Broadcast(Result);
		for (const FPDProfileSaveResult& Cancellation : Cancelled)
		{
			OnSaveComplete.Broadcast(Cancellation);
		}
	}
	else
	{
		OnSaveComplete.Broadcast(Result);
	}
	bDispatchingResults = false;
	BeginNextSave();
}
