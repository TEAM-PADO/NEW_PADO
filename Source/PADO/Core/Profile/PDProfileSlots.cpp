#include "Core/Profile/PDProfileSubsystem.h"

#include "Core/Profile/PDProfileSaveGame.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Kismet/GameplayStatics.h"
#include "OnlineSubsystem.h"
#include "PADO.h"

namespace PDProfileSlots
{
	/** PC 파일은 기존 규칙대로 계정별 파일명으로 나누며 사용자 인덱스는 0으로 유지합니다. */
	constexpr int32 UserIndex = 0;
}

FString UPDProfileSubsystem::GetProfileSlotId(const int32 SlotIndex)
{
	return SlotIndex >= 0 && SlotIndex < MaxProfileSlots ? FString::Printf(TEXT("slot%d"), SlotIndex + 1) : FString();
}

EPDProfileResultCode UPDProfileSubsystem::ResolveAccountRules(const FName Provider, const bool bLoggedIn,
	const FString& UniqueId, const int32 PIEInstance, FString& OutOwnerId)
{
	OutOwnerId.Reset();
	if (Provider == FName(TEXT("STEAM")))
	{
		if (!bLoggedIn || UniqueId.IsEmpty())
		{
			return EPDProfileResultCode::NotLoggedIn;
		}
		/** 기존 UI의 Steam UniqueId 문자열을 그대로 사용해 파일 이름을 바꾸지 않습니다. */
		OutOwnerId = UniqueId;
		return EPDProfileResultCode::Success;
	}
#if !UE_BUILD_SHIPPING
	if (Provider == FName(TEXT("NULL")))
	{
		OutOwnerId = PIEInstance > 0 ? FString::Printf(TEXT("Local_%d"), PIEInstance) : TEXT("Local");
		return EPDProfileResultCode::Success;
	}
#endif
	return EPDProfileResultCode::AccountUnavailable;
}

EPDProfileResultCode UPDProfileSubsystem::GetLocalProfileOwnerId(FString& OutOwnerId) const
{
	OutOwnerId.Reset();
#if WITH_DEV_AUTOMATION_TESTS
	if (!AutomationOwnerId.IsEmpty())
	{
		OutOwnerId = AutomationOwnerId;
		return EPDProfileResultCode::Success;
	}
#endif
	const ULocalPlayer* Player = GetGameInstance() ? GetGameInstance()->GetFirstGamePlayer() : nullptr;
	const IOnlineSubsystem* Online = IOnlineSubsystem::Get();
	if (!Player || !Online)
	{
		return EPDProfileResultCode::AccountUnavailable;
	}
	const IOnlineIdentityPtr Identity = Online->GetIdentityInterface();
	const int32 User = Player->GetControllerId();
	const bool bLoggedIn = Identity.IsValid() && Identity->GetLoginStatus(User) == ELoginStatus::LoggedIn;
	const FUniqueNetIdPtr Id = Identity.IsValid() ? Identity->GetUniquePlayerId(User) : nullptr;
	const UWorld* World = Player->GetWorld();
	const int32 PIEInstance = World && World->WorldType == EWorldType::PIE ? World->GetOutermost()->GetPIEInstanceID() : INDEX_NONE;
	return ResolveAccountRules(Online->GetSubsystemName(), bLoggedIn, Id.IsValid() ? Id->ToString() : FString(), PIEInstance, OutOwnerId);
}

bool UPDProfileSubsystem::CanUseSelectedProfileForSession(FString& OutError) const
{
	EPDProfileResultCode Code;
	if (!CanSelectProfile(OutError, Code))
	{
		OutError = DescribeResult(Code);
		return false;
	}
	if (!bHasProfile || SelectedSlotName.IsEmpty() || !Profile.ProfileId.IsValid() || Profile.ProfileRevision <= 0)
	{
		OutError = DescribeResult(EPDProfileResultCode::NoProfile);
		return false;
	}
	FString OwnerId;
	Code = GetLocalProfileOwnerId(OwnerId);
	if (Code != EPDProfileResultCode::Success || OwnerId != SelectedOwnerId)
	{
		OutError = DescribeResult(Code == EPDProfileResultCode::Success ? EPDProfileResultCode::AccountChanged : Code);
		return false;
	}
	if (Profile.ActiveRaidId.IsValid())
	{
		OutError = TEXT("미완료 출격 복구와 저장을 완료한 뒤 참가해 주세요.");
		return false;
	}
	return FPDProfileData::ValidatePersistentProgress(Profile.NPCProgress, Profile.LastSelectedAbility, OutError);
}

FString UPDProfileSubsystem::DescribeResult(const EPDProfileResultCode Code)
{
	switch (Code)
	{
	case EPDProfileResultCode::Success: return FString();
	case EPDProfileResultCode::Pending: return TEXT("프로필 요청을 접수했습니다. 완료 결과를 기다려 주세요.");
	case EPDProfileResultCode::InvalidSlot: return TEXT("슬롯 번호는 0~2만 사용할 수 있습니다.");
	case EPDProfileResultCode::AccountUnavailable: return TEXT("로컬 플레이어 또는 지원하는 로그인 계정을 사용할 수 없습니다.");
	case EPDProfileResultCode::NotLoggedIn: return TEXT("Steam 로그인 후 다시 요청해 주세요.");
	case EPDProfileResultCode::AccountChanged: return TEXT("현재 계정이 작업 또는 선택 프로필의 소유 계정과 다릅니다.");
	case EPDProfileResultCode::Busy: return TEXT("다른 프로필 작업 또는 자동 재시도가 진행 중입니다.");
	case EPDProfileResultCode::SessionBound: return TEXT("세션 참여 중에는 슬롯 조회·교체·삭제를 할 수 없습니다.");
	case EPDProfileResultCode::UnsavedChanges: return TEXT("미저장 변경을 먼저 저장해야 합니다.");
	case EPDProfileResultCode::SlotOccupied: return TEXT("이미 저장 파일이 존재합니다. 기존 슬롯을 로드해야 합니다.");
	case EPDProfileResultCode::SlotNotFound: return TEXT("해당 슬롯에 저장 파일이 없습니다.");
	case EPDProfileResultCode::ReadFailed: return TEXT("저장 파일을 읽을 수 없습니다. 기존 파일은 유지합니다.");
	case EPDProfileResultCode::UnsupportedVersion: return TEXT("지원하지 않는 저장·아이템 스냅샷·NPC 진행 형식입니다.");
	case EPDProfileResultCode::OwnerMismatch: return TEXT("저장 파일의 소유 계정이 일치하지 않습니다.");
	case EPDProfileResultCode::InvalidProfile: return TEXT("저장된 프로필 식별자 또는 변경 버전이 유효하지 않습니다.");
	case EPDProfileResultCode::InvalidIdentifier: return TEXT("계정 ID 또는 슬롯 ID 형식이 올바르지 않습니다.");
	case EPDProfileResultCode::NoProfile: return TEXT("선택한 개인 프로필이 없습니다.");
	case EPDProfileResultCode::RequestLimit: return TEXT("저장 요청 번호 또는 대기 큐 한도에 도달했습니다.");
	case EPDProfileResultCode::SaveFailed: return TEXT("개인 프로필 저장에 실패했습니다. 최신 캐시는 유지합니다.");
	case EPDProfileResultCode::Cancelled: return TEXT("앞선 저장 실패로 대기 요청이 취소됐습니다.");
	case EPDProfileResultCode::DeleteFailed: return TEXT("저장 파일 삭제에 실패했습니다. 선택 캐시는 유지합니다.");
	case EPDProfileResultCode::ShuttingDown: return TEXT("개인 프로필 시스템이 종료 중입니다.");
	default: return TEXT("알 수 없는 개인 프로필 처리 결과입니다.");
	}
}

EPDProfileResultCode UPDProfileSubsystem::ValidateProfileFile(const USaveGame* Loaded, const FString& ExpectedOwnerId)
{
	const UPDProfileSaveGame* Save = Cast<UPDProfileSaveGame>(Loaded);
	if (!Save)
	{
		return EPDProfileResultCode::ReadFailed;
	}
	if (Save->SaveVersion < UPDProfileSaveGame::MinimumSupportedSaveVersion
		|| Save->SaveVersion > UPDProfileSaveGame::CurrentSaveVersion
		|| Save->Profile.NPCProgress.SchemaVersion != FPDServiceProgressData::CurrentSchemaVersion
		|| (Save->Profile.bHasItemSnapshot && !FPDPersonalItemSnapshot::IsSupportedVersion(Save->Profile.Items.Version)))
	{
		return EPDProfileResultCode::UnsupportedVersion;
	}
	if (Save->OwnerId != ExpectedOwnerId)
	{
		return EPDProfileResultCode::OwnerMismatch;
	}
	if (!Save->Profile.ProfileId.IsValid() || Save->Profile.ProfileRevision <= 0
		|| (Save->SaveVersion >= 2 && Save->Profile.ActiveRaidId.IsValid() && Save->Profile.ProfileRevision == MAX_int64))
	{
		return EPDProfileResultCode::InvalidProfile;
	}
	FString Error;
	if (!FPDProfileData::ValidatePersistentProgress(Save->Profile.NPCProgress, Save->Profile.LastSelectedAbility, Error))
	{
		return EPDProfileResultCode::InvalidProfile;
	}
	return EPDProfileResultCode::Success;
}

FPDProfileOperationResult UPDProfileSubsystem::MakeSlotResult(const EPDProfileOperation Operation,
	const int32 SlotIndex, const EPDProfileResultCode Code) const
{
	FPDProfileOperationResult Result;
	Result.Operation = Operation;
	Result.SlotIndex = SlotIndex;
	Result.Code = Code;
	Result.Error = DescribeResult(Code);
	return Result;
}

EPDProfileResultCode UPDProfileSubsystem::ValidateSlotRequest(const EPDProfileOperation Operation, const int32 SlotIndex, FString& OutOwnerId) const
{
	if (bDeinitializing)
	{
		return EPDProfileResultCode::ShuttingDown;
	}
	const bool bAllowDirty = Operation == EPDProfileOperation::QuerySlots || Operation == EPDProfileOperation::SaveProfile;
	if (!bAllowDirty && GetProfileSlotId(SlotIndex).IsEmpty())
	{
		return EPDProfileResultCode::InvalidSlot;
	}
	const EPDProfileResultCode AccountCode = GetLocalProfileOwnerId(OutOwnerId);
	if (AccountCode != EPDProfileResultCode::Success)
	{
		return AccountCode;
	}
	FString Error;
	EPDProfileResultCode SelectionCode;
	if (!CanSelectProfile(Error, SelectionCode, bAllowDirty))
	{
		return SelectionCode;
	}
	/** 파일 저장용 번호도 하나 더 필요할 수 있으므로 소진 직전 요청을 받지 않습니다. */
	if (NextRequestId >= MAX_int64 - 1)
	{
		return EPDProfileResultCode::RequestLimit;
	}
	return EPDProfileResultCode::Success;
}

FPDProfileOperationResult UPDProfileSubsystem::BeginSlotOperation(const EPDProfileOperation Operation,
	const int32 SlotIndex, const FString& OwnerId)
{
	ActiveSlotOperation = MakeSlotResult(Operation, SlotIndex, EPDProfileResultCode::Pending);
	ActiveSlotOperation.RequestId = ++NextRequestId;
	SlotOperationOwnerId = OwnerId;
	SlotOperationFile.Reset();
	if (SlotIndex != INDEX_NONE)
	{
		MakeSlotName(OwnerId, GetProfileSlotId(SlotIndex), SlotOperationFile);
	}
	SlotOperationSaveId = 0;
	/** 즉시 실패하는 엔진 콜백도 반환된 접수 결과보다 먼저 UI에 도착하지 않도록 다음 Tick에서 시작합니다. */
	SlotOperationTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::ExecuteSlotOperation));
	return ActiveSlotOperation;
}

FPDProfileOperationResult UPDProfileSubsystem::RequestQueryProfileSlots()
{
	FString OwnerId;
	const EPDProfileResultCode Code = ValidateSlotRequest(EPDProfileOperation::QuerySlots, INDEX_NONE, OwnerId);
	if (Code != EPDProfileResultCode::Success)
	{
		return MakeSlotResult(EPDProfileOperation::QuerySlots, INDEX_NONE, Code);
	}
	QuerySlotCursor = 0;
	return BeginSlotOperation(EPDProfileOperation::QuerySlots, INDEX_NONE, OwnerId);
}

FPDProfileOperationResult UPDProfileSubsystem::RequestCreateProfileSlot(const int32 SlotIndex)
{
	FString OwnerId;
	const EPDProfileResultCode Code = ValidateSlotRequest(EPDProfileOperation::CreateSlot, SlotIndex, OwnerId);
	return Code == EPDProfileResultCode::Success ? BeginSlotOperation(EPDProfileOperation::CreateSlot, SlotIndex, OwnerId)
		: MakeSlotResult(EPDProfileOperation::CreateSlot, SlotIndex, Code);
}

FPDProfileOperationResult UPDProfileSubsystem::RequestLoadProfileSlot(const int32 SlotIndex)
{
	FString OwnerId;
	const EPDProfileResultCode Code = ValidateSlotRequest(EPDProfileOperation::LoadSlot, SlotIndex, OwnerId);
	return Code == EPDProfileResultCode::Success ? BeginSlotOperation(EPDProfileOperation::LoadSlot, SlotIndex, OwnerId)
		: MakeSlotResult(EPDProfileOperation::LoadSlot, SlotIndex, Code);
}

FPDProfileOperationResult UPDProfileSubsystem::RequestDeleteProfileSlot(const int32 SlotIndex)
{
	FString OwnerId;
	const EPDProfileResultCode Code = ValidateSlotRequest(EPDProfileOperation::DeleteSlot, SlotIndex, OwnerId);
	return Code == EPDProfileResultCode::Success ? BeginSlotOperation(EPDProfileOperation::DeleteSlot, SlotIndex, OwnerId)
		: MakeSlotResult(EPDProfileOperation::DeleteSlot, SlotIndex, Code);
}

FPDProfileOperationResult UPDProfileSubsystem::RequestSaveSelectedProfile(const bool bRetryOnFailure)
{
	FString OwnerId;
	EPDProfileResultCode Code = ValidateSlotRequest(EPDProfileOperation::SaveProfile, INDEX_NONE, OwnerId);
	int32 SlotIndex = INDEX_NONE;
	if (Code == EPDProfileResultCode::Success)
	{
		if (!bHasProfile)
		{
			Code = EPDProfileResultCode::NoProfile;
		}
		else if (OwnerId != SelectedOwnerId)
		{
			Code = EPDProfileResultCode::AccountChanged;
		}
		else
		{
			for (int32 Index = 0; Index < MaxProfileSlots; ++Index)
			{
				FString File;
				MakeSlotName(OwnerId, GetProfileSlotId(Index), File);
				if (File == SelectedSlotName)
				{
					SlotIndex = Index;
					break;
				}
			}
			if (SlotIndex == INDEX_NONE)
			{
				Code = EPDProfileResultCode::InvalidSlot;
			}
		}
	}
	if (Code != EPDProfileResultCode::Success)
	{
		return MakeSlotResult(EPDProfileOperation::SaveProfile, SlotIndex, Code);
	}
	bSlotSaveRetryOnFailure = bRetryOnFailure;
	return BeginSlotOperation(EPDProfileOperation::SaveProfile, SlotIndex, OwnerId);
}

bool UPDProfileSubsystem::IsSlotOperationAccountCurrent() const
{
	FString OwnerId;
	return GetLocalProfileOwnerId(OwnerId) == EPDProfileResultCode::Success && OwnerId == SlotOperationOwnerId;
}

bool UPDProfileSubsystem::ExecuteSlotOperation(float DeltaSeconds)
{
	SlotOperationTicker.Reset();
	if (bDeinitializing || ActiveSlotOperation.RequestId == 0)
	{
		return false;
	}
	if (!IsSlotOperationAccountCurrent())
	{
		CompleteSlotOperation(EPDProfileResultCode::AccountChanged);
		return false;
	}
	TGuardValue<bool> Executing(bExecutingSlotOperation, true);
	FString Error;
	switch (ActiveSlotOperation.Operation)
	{
	case EPDProfileOperation::QuerySlots:
		AdvanceSlotQuery();
		break;
	case EPDProfileOperation::DeleteSlot:
		ExecuteSlotDelete();
		break;
	case EPDProfileOperation::LoadSlot:
		if (!UGameplayStatics::DoesSaveGameExist(SlotOperationFile, PDProfileSlots::UserIndex))
		{
			CompleteSlotOperation(EPDProfileResultCode::SlotNotFound);
		}
		else if (!RequestLoadProfile(SlotOperationOwnerId, GetProfileSlotId(ActiveSlotOperation.SlotIndex), Error))
		{
			CompleteSlotOperation(LastResultCode, Error);
		}
		break;
	case EPDProfileOperation::CreateSlot:
		if (!CreateProfile(SlotOperationOwnerId, GetProfileSlotId(ActiveSlotOperation.SlotIndex), Error))
		{
			CompleteSlotOperation(LastResultCode, Error);
			break;
		}
		bSlotSaveRetryOnFailure = false;
		[[fallthrough]];
	case EPDProfileOperation::SaveProfile:
		SlotOperationSaveId = NextRequestId + 1;
		if (RequestSave(Error, bSlotSaveRetryOnFailure) == 0)
		{
			CompleteSlotOperation(LastResultCode, Error);
		}
		break;
	default:
		CompleteSlotOperation(EPDProfileResultCode::InvalidProfile);
		break;
	}
	return false;
}

void UPDProfileSubsystem::AdvanceSlotQuery()
{
	if (bDeinitializing || ActiveSlotOperation.Operation != EPDProfileOperation::QuerySlots || !ActiveSlotOperation.RequestId)
	{
		return;
	}
	if (!IsSlotOperationAccountCurrent())
	{
		CompleteSlotOperation(EPDProfileResultCode::AccountChanged);
		return;
	}
	while (QuerySlotCursor < MaxProfileSlots)
	{
		FPDProfileSlotInfo& Info = ActiveSlotOperation.Slots.AddDefaulted_GetRef();
		Info.SlotIndex = QuerySlotCursor;
		Info.SlotId = GetProfileSlotId(QuerySlotCursor);
		FString File;
		MakeSlotName(SlotOperationOwnerId, Info.SlotId, File);
		Info.bExists = UGameplayStatics::DoesSaveGameExist(File, PDProfileSlots::UserIndex);
		if (Info.bExists)
		{
			Info.Code = EPDProfileResultCode::Pending;
			UGameplayStatics::AsyncLoadGameFromSlot(File, PDProfileSlots::UserIndex, FAsyncLoadGameFromSlotDelegate::CreateUObject(this,
				&ThisClass::HandleSlotQueryLoaded, ActiveSlotOperation.RequestId, QuerySlotCursor));
			return;
		}
		++QuerySlotCursor;
	}
	CompleteSlotOperation(EPDProfileResultCode::Success);
}

void UPDProfileSubsystem::HandleSlotQueryLoaded(const FString& SlotName, int32 UserIndex, USaveGame* Loaded,
	const int64 RequestId, const int32 SlotIndex)
{
	if (bDeinitializing || ActiveSlotOperation.RequestId != RequestId || QuerySlotCursor != SlotIndex)
	{
		return;
	}
	if (!IsSlotOperationAccountCurrent())
	{
		CompleteSlotOperation(EPDProfileResultCode::AccountChanged);
		return;
	}
	FPDProfileSlotInfo& Info = ActiveSlotOperation.Slots[SlotIndex];
	Info.Code = ValidateProfileFile(Loaded, SlotOperationOwnerId);
	if (Info.Code == EPDProfileResultCode::Success)
	{
		const UPDProfileSaveGame* Save = CastChecked<UPDProfileSaveGame>(Loaded);
		Info.ProfileId = Save->Profile.ProfileId;
		Info.ProfileRevision = Save->Profile.ProfileRevision;
		Info.LastSavedAtUtc = Save->LastSavedAtUtc;
		Info.bHasUnfinishedRaid = Save->SaveVersion >= 2 && Save->Profile.ActiveRaidId.IsValid();
	}
	++QuerySlotCursor;
	AdvanceSlotQuery();
}

void UPDProfileSubsystem::ExecuteSlotDelete()
{
	if (!UGameplayStatics::DoesSaveGameExist(SlotOperationFile, PDProfileSlots::UserIndex))
	{
		CompleteSlotOperation(EPDProfileResultCode::SlotNotFound);
		return;
	}
#if WITH_DEV_AUTOMATION_TESTS
	if (bAutomationFailNextDelete)
	{
		bAutomationFailNextDelete = false;
		CompleteSlotOperation(EPDProfileResultCode::DeleteFailed);
		return;
	}
#endif
	/** 엔진의 단일 슬롯 삭제만 사용합니다. 사용자 디렉터리 탐색·직접 파일 삭제·자동 백업 삭제는 하지 않습니다. */
	if (!UGameplayStatics::DeleteGameInSlot(SlotOperationFile, PDProfileSlots::UserIndex))
	{
		CompleteSlotOperation(EPDProfileResultCode::DeleteFailed);
		return;
	}
	if (SelectedOwnerId == SlotOperationOwnerId && SelectedSlotName == SlotOperationFile)
	{
		Profile = FPDProfileData();
		SelectedSlotName.Reset();
		SelectedOwnerId.Reset();
		LastSavedRevision = 0;
		LastSavedAtUtc = FDateTime();
		bHasProfile = false;
		bRecoveredUnfinishedRaid = false;
		ReleaseSessionBinding();
	}
	CompleteSlotOperation(EPDProfileResultCode::Success);
}

bool UPDProfileSubsystem::IsSlotOperationBlockingLegacyRequests() const
{
	return ActiveSlotOperation.RequestId > 0 && !bExecutingSlotOperation;
}

void UPDProfileSubsystem::CompleteSlotOperation(const EPDProfileResultCode Code, const FString& Error)
{
	if (!ActiveSlotOperation.RequestId)
	{
		return;
	}
	FPDProfileOperationResult Result = MoveTemp(ActiveSlotOperation);
	Result.Code = Code;
	Result.Error = Error.IsEmpty() ? DescribeResult(Code) : Error;
	if (Code == EPDProfileResultCode::AccountChanged)
	{
		Result.Slots.Reset();
	}
	ActiveSlotOperation = FPDProfileOperationResult();
	SlotOperationOwnerId.Reset();
	SlotOperationFile.Reset();
	SlotOperationSaveId = 0;
	/** 완료 통지 안의 재진입은 거절합니다. 다음 UI 갱신에서 새 요청을 시작합니다. */
	TGuardValue<bool> Dispatching(bDispatchingResults, true);
	UE_LOG(LogPDSession, Display, TEXT("PD.Profile.UI: Request=%lld Operation=%s Code=%s Slot=%d Error=%s"),
		Result.RequestId, *UEnum::GetValueAsString(Result.Operation), *UEnum::GetValueAsString(Code), Result.SlotIndex, *Result.Error);
	for (const FPDProfileSlotInfo& Slot : Result.Slots)
	{
		UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Slot: Index=%d Id=%s Exists=%d Code=%s Profile=%s Revision=%lld UnfinishedRaid=%d LastSavedAtUtc=%s"),
			Slot.SlotIndex, *Slot.SlotId, Slot.bExists, *UEnum::GetValueAsString(Slot.Code),
			*Slot.ProfileId.ToString(), Slot.ProfileRevision, Slot.bHasUnfinishedRaid, *Slot.LastSavedAtUtc.ToIso8601());
	}
	OnProfileOperationComplete.Broadcast(Result);
}

void UPDProfileSubsystem::CompleteSlotLoad(const EPDProfileResultCode Code, const FString& Error)
{
	if (ActiveSlotOperation.Operation == EPDProfileOperation::LoadSlot)
	{
		CompleteSlotOperation(Code, Error);
	}
}

void UPDProfileSubsystem::CompleteSlotSave(const FPDProfileSaveResult& Result)
{
	if (SlotOperationSaveId == Result.RequestId && ActiveSlotOperation.RequestId > 0)
	{
		if (IsSlotOperationAccountCurrent())
		{
			CompleteSlotOperation(Result.Code, Result.Error);
		}
		else
		{
			CompleteSlotOperation(EPDProfileResultCode::AccountChanged);
		}
	}
}
