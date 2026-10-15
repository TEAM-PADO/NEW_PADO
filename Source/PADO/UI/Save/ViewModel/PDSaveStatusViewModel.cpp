// Copyright PADO. All Rights Reserved.

#include "UI/Save/ViewModel/PDSaveStatusViewModel.h"

#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/Struct/PDProfileSaveResult.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "HAL/PlatformTime.h"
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

EPDSaveStatus UPDSaveStatusViewModel::GetStatus() const
{
	if (!Profile) return EPDSaveStatus::Hidden;
	return ComputeStatus(Profile->HasProfile(), Profile->IsSaveRetryPending(),
		Profile->IsBusy() && !Profile->IsLoadingProfile(), bLastSaveFailed, Profile->IsDirty(),
		LastSavedAt < 0.0 ? -1.0 : FPlatformTime::Seconds() - LastSavedAt);
}

bool UPDSaveStatusViewModel::IsSaveAtRisk() const
{
	const EPDSaveStatus Status = GetStatus();
	return Status == EPDSaveStatus::Saving || Status == EPDSaveStatus::Retrying || Status == EPDSaveStatus::Failed;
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
