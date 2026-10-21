// Copyright PADO. All Rights Reserved.

#include "UI/Save/ViewModel/PDSaveStatusViewModel.h"

#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/Struct/PDProfileSaveResult.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "HAL/PlatformTime.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/PDUILog.h"

EPDSaveStatus UPDSaveStatusViewModel::ComputeStatus(const bool bHasProfile, const bool bRetryPending, const bool bSaving,
	const bool bLastSaveFailed, const bool bDirty, const double SecondsSinceSaved)
{
	if (!bHasProfile) return EPDSaveStatus::Hidden;
	if (bRetryPending) return EPDSaveStatus::Retrying;
	if (bSaving) return EPDSaveStatus::Saving;
	if (bLastSaveFailed) return EPDSaveStatus::Failed;
	// 저장 뒤 다시 바뀐 데이터가 있으면 "저장됨"을 보여 주지 않는다.
	if (!bDirty && SecondsSinceSaved >= 0.0 && SecondsSinceSaved < SavedDisplaySeconds) return EPDSaveStatus::Saved;
	return EPDSaveStatus::Hidden;
}

EPDSaveStatus UPDSaveStatusViewModel::MergeServiceSave(const EPDSaveStatus ProfileStatus, const bool bHasServiceSave,
	const EPDServiceFileSaveState ServiceState, const double SecondsSinceServiceChange)
{
	auto Rank = [](const EPDSaveStatus Status)
	{
		switch (Status)
		{
		case EPDSaveStatus::Retrying: return 5;
		case EPDSaveStatus::Failed: return 4;
		case EPDSaveStatus::Saving: return 3;
		case EPDSaveStatus::Waiting: return 2;
		case EPDSaveStatus::Saved: return 1;
		default: return 0;
		}
	};
	EPDSaveStatus Service = EPDSaveStatus::Hidden;
	if (bHasServiceSave)
	{
		switch (ServiceState)
		{
		case EPDServiceFileSaveState::NotScheduled: Service = EPDSaveStatus::Waiting; break;
		case EPDServiceFileSaveState::Pending: Service = EPDSaveStatus::Saving; break;
		case EPDServiceFileSaveState::Failed: Service = EPDSaveStatus::Failed; break;
		case EPDServiceFileSaveState::Saved:
			// 개인 저장처럼 "저장됨"은 잠깐만 보인다.
			Service = SecondsSinceServiceChange >= 0.0 && SecondsSinceServiceChange < SavedDisplaySeconds ? EPDSaveStatus::Saved : EPDSaveStatus::Hidden;
			break;
		}
	}
	return Rank(Service) > Rank(ProfileStatus) ? Service : ProfileStatus;
}

EPDSaveStatus UPDSaveStatusViewModel::GetStatus() const
{
	const EPDSaveStatus ProfileStatus = Profile ? ComputeStatus(Profile->HasProfile(), Profile->IsSaveRetryPending(),
		Profile->IsBusy() && !Profile->IsLoadingProfile(), bLastSaveFailed, Profile->IsDirty(),
		LastSavedAt < 0.0 ? -1.0 : FPlatformTime::Seconds() - LastSavedAt) : EPDSaveStatus::Hidden;
	// NPC 거래의 파일 저장은 코어가 요청별로 알려 준다. NPC 창을 닫아도 여기서 보인다.
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	const UPDServiceRequestSubsystem* Requests = Player ? Player->GetSubsystem<UPDServiceRequestSubsystem>() : nullptr;
	if (!Requests || !Requests->HasSaveState()) return ProfileStatus;
	return MergeServiceSave(ProfileStatus, true, Requests->GetLatestSave().State, FPlatformTime::Seconds() - Requests->GetLatestSaveChangedAt());
}

bool UPDSaveStatusViewModel::IsSaveAtRisk() const
{
	const EPDSaveStatus Status = GetStatus();
	return Status == EPDSaveStatus::Waiting || Status == EPDSaveStatus::Saving || Status == EPDSaveStatus::Retrying || Status == EPDSaveStatus::Failed;
}

bool UPDSaveStatusViewModel::RequestRetrySave()
{
	if (!Profile || !CanRetrySave()) return false;
	FString Error;
	if (Profile->RequestSave(Error, true) != 0) return true;
	UE_LOG(LogPDUI, Warning, TEXT("Manual profile save was not queued: %s"), *Error);
	return false;
}

void UPDSaveStatusViewModel::OnViewModelInitialized()
{
	ULocalPlayer* Player = GetOwningLocalPlayer();
	UGameInstance* Instance = Player ? Player->GetGameInstance() : nullptr;
	// 저장 기능은 첫 번째 로컬 플레이어만 사용한다.
	Profile = Instance && Instance->GetFirstGamePlayer() == Player ? Instance->GetSubsystem<UPDProfileSubsystem>() : nullptr;
	if (Profile) Profile->OnSaveComplete.AddDynamic(this, &ThisClass::HandleSaveComplete);
}

void UPDSaveStatusViewModel::OnViewModelDeinitialized()
{
	if (Profile) Profile->OnSaveComplete.RemoveDynamic(this, &ThisClass::HandleSaveComplete);
	Profile = nullptr;
	bLastSaveFailed = false;
	LastSavedAt = -1.0;
}

void UPDSaveStatusViewModel::HandleSaveComplete(const FPDProfileSaveResult& Result)
{
	// 슬롯을 바꾼 뒤 도착한 이전 슬롯 결과는 표시하지 않는다.
	if (!Profile || Result.SlotName != Profile->GetSelectedSlotName()) return;
	bLastSaveFailed = !Result.bSuccess;
	if (Result.bSuccess) LastSavedAt = FPlatformTime::Seconds();
}
