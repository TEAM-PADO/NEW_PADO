#include "Core/Profile/PDProfileSubsystem.h"

#if !UE_BUILD_SHIPPING

#include "Character/PDPlayerState.h"
#include "Character/PDPlayerController.h"
#include "Core/Profile/PDSessionProfileSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/PDInventoryComponent.h"
#include "PADO.h"

namespace PDProfileDebug
{
	/** UI 슬롯 명령도 기존 프로필 콘솔에 모으며 삭제는 명시적인 확인 인자를 요구합니다. */
	const TCHAR* Usage = TEXT("PD.Profile <Create|Load> <OwnerId> <SlotId> / <Save|Capture|Status|Submit|Retry|SessionStatus|Owner|Slots|SlotSave> / <SlotCreate|SlotLoad> <0~2> / SlotDelete <0~2> CONFIRM / Checkpoint [PlayerIndex] / FailNextSaves <0~8>");

	/** 개발 콘솔의 인자 검증 및 실행 결과를 기존 세션 로그로 출력합니다. */
	void Execute(const TArray<FString>& Args, UWorld* World)
	{
		UPDProfileSubsystem* Profile = World && World->GetGameInstance()
			? World->GetGameInstance()->GetSubsystem<UPDProfileSubsystem>() : nullptr;
		if (!Profile || Args.IsEmpty())
		{
			UE_LOG(LogPDSession, Display, TEXT("%s"), Usage);
			return;
		}
		FString Error;
		bool bAccepted = false;
		if (Args.Num() == 1 && Args[0].Equals(TEXT("Owner"), ESearchCase::IgnoreCase))
		{
			FString OwnerId;
			const EPDProfileResultCode Code = Profile->GetLocalProfileOwnerId(OwnerId);
			UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Owner: Code=%s Owner=%s"), *UEnum::GetValueAsString(Code), *OwnerId);
			return;
		}
		if (Args[0].Equals(TEXT("Slots"), ESearchCase::IgnoreCase)
			|| Args[0].Equals(TEXT("SlotSave"), ESearchCase::IgnoreCase)
			|| Args[0].Equals(TEXT("SlotCreate"), ESearchCase::IgnoreCase)
			|| Args[0].Equals(TEXT("SlotLoad"), ESearchCase::IgnoreCase)
			|| Args[0].Equals(TEXT("SlotDelete"), ESearchCase::IgnoreCase))
		{
			FPDProfileOperationResult Receipt;
			int32 SlotIndex = INDEX_NONE;
			if (Args.Num() == 1 && Args[0].Equals(TEXT("Slots"), ESearchCase::IgnoreCase))
			{
				Receipt = Profile->RequestQueryProfileSlots();
			}
			else if (Args.Num() == 1 && Args[0].Equals(TEXT("SlotSave"), ESearchCase::IgnoreCase))
			{
				Receipt = Profile->RequestSaveSelectedProfile();
			}
			else if (Args.Num() >= 2 && LexTryParseString(SlotIndex, *Args[1])
				&& ((Args.Num() == 2 && !Args[0].Equals(TEXT("SlotDelete"), ESearchCase::IgnoreCase))
					|| (Args.Num() == 3 && Args[0].Equals(TEXT("SlotDelete"), ESearchCase::IgnoreCase)
						&& Args[2].Equals(TEXT("CONFIRM"), ESearchCase::CaseSensitive))))
			{
				if (Args[0].Equals(TEXT("SlotCreate"), ESearchCase::IgnoreCase))
				{
					Receipt = Profile->RequestCreateProfileSlot(SlotIndex);
				}
				else if (Args[0].Equals(TEXT("SlotLoad"), ESearchCase::IgnoreCase))
				{
					Receipt = Profile->RequestLoadProfileSlot(SlotIndex);
				}
				else if (Args[0].Equals(TEXT("SlotDelete"), ESearchCase::IgnoreCase))
				{
					Receipt = Profile->RequestDeleteProfileSlot(SlotIndex);
				}
				else
				{
					UE_LOG(LogPDSession, Display, TEXT("%s"), Usage);
					return;
				}
			}
			else
			{
				UE_LOG(LogPDSession, Display, TEXT("%s"), Usage);
				return;
			}
			UE_LOG(LogPDSession, Display, TEXT("PD.Profile.UI.Accept: Request=%lld Code=%s Error=%s"),
				Receipt.RequestId, *UEnum::GetValueAsString(Receipt.Code), *Receipt.Error);
			return;
		}
		if (Args.Num() == 1 && (Args[0].Equals(TEXT("Submit"), ESearchCase::IgnoreCase) || Args[0].Equals(TEXT("Retry"), ESearchCase::IgnoreCase)))
		{
			APDPlayerController* Controller = Cast<APDPlayerController>(World->GetFirstPlayerController());
			if (Controller)
			{
				if (Args[0].Equals(TEXT("Submit"), ESearchCase::IgnoreCase))
				{
					Controller->RequestSubmitProfile();
				}
				else
				{
					Controller->RequestRetryProfileCheckpoint();
				}
			}
			UE_LOG(LogPDSession, Display, TEXT("PD.Profile.%s: Controller=%d"), *Args[0], Controller != nullptr);
			return;
		}
		if (Args.Num() <= 2 && Args[0].Equals(TEXT("Checkpoint"), ESearchCase::IgnoreCase))
		{
			/** 호스트만 시험 결과를 확정합니다. 원격 클라이언트가 새 저장 결과를 요청할 수 없습니다. */
			int32 TargetIndex = 0;
			if (World->GetNetMode() == NM_Client || (Args.Num() == 2 && (!LexTryParseString(TargetIndex, *Args[1]) || TargetIndex < 0)))
			{
				UE_LOG(LogPDSession, Display, TEXT("PD.Profile Checkpoint [PlayerIndex]: 서버에서만 유효한 참가자 순번을 사용하세요."));
				return;
			}
			int32 Index = 0;
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It, ++Index)
			{
				if (Index == TargetIndex && It->IsValid())
				{
					APDPlayerController* Controller = Cast<APDPlayerController>(It->Get());
					bAccepted = Controller && Controller->TrySaveProfileCheckpoint(Error);
					break;
				}
			}
			UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Checkpoint: PlayerIndex=%d Accepted=%d Error=%s"), TargetIndex, bAccepted, *Error);
			return;
		}
		if (Args.Num() == 1 && Args[0].Equals(TEXT("SessionStatus"), ESearchCase::IgnoreCase))
		{
			const UPDSessionProfileSubsystem* Profiles = World->GetGameInstance()->GetSubsystem<UPDSessionProfileSubsystem>();
			int32 Index = 0;
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It, ++Index)
			{
				const APDPlayerController* Controller = It->IsValid() ? Cast<APDPlayerController>(It->Get()) : nullptr;
				const FPDSessionPlayerProfile* Cached = Controller && Profiles ? Profiles->FindProfile(Controller->GetSessionProfileParticipantId()) : nullptr;
				UE_LOG(LogPDSession, Display, TEXT("PD.Profile.SessionStatus: PlayerIndex=%d Ready=%d Cached=%d Result=%s Pending=%d ActiveRaid=%s ResolvedRaid=%s SavedRevision=%lld Error=%s"),
					Index, Controller && Controller->IsSessionProfileReady(), Cached != nullptr,
					Cached ? *Cached->Checkpoint.ResultId.ToString() : TEXT("None"), Cached && Cached->HasUnfinishedCheckpoint(),
					Cached ? *Cached->ActiveRaidId.ToString() : TEXT("None"), Cached ? *Cached->ResolvedRaidId.ToString() : TEXT("None"),
					Cached ? Cached->LastSavedClientRevision : 0, Cached ? *Cached->LastSaveError : TEXT(""));
			}
			return;
		}
		if (Args.Num() == 3 && Args[0].Equals(TEXT("Create"), ESearchCase::IgnoreCase))
		{
			bAccepted = Profile->CreateProfile(Args[1], Args[2], Error);
		}
		else if (Args.Num() == 3 && Args[0].Equals(TEXT("Load"), ESearchCase::IgnoreCase))
		{
			bAccepted = Profile->RequestLoadProfile(Args[1], Args[2], Error);
		}
		else if (Args.Num() == 1 && Args[0].Equals(TEXT("Save"), ESearchCase::IgnoreCase))
		{
			bAccepted = Profile->RequestSave(Error, true) > 0;
		}
		else if (Args.Num() == 2 && Args[0].Equals(TEXT("FailNextSaves"), ESearchCase::IgnoreCase))
		{
			int32 Count = 0;
			if (!LexTryParseString(Count, *Args[1]) || Count < 0 || Count > 8)
			{
				Error = TEXT("PD.Profile FailNextSaves <0~8>: 로컬 저장 실패 시험 횟수를 입력하세요.");
			}
			else
			{
				Profile->SetDebugSaveFailures(Count);
				bAccepted = true;
			}
		}
		else if (Args.Num() == 1 && Args[0].Equals(TEXT("Capture"), ESearchCase::IgnoreCase))
		{
			const APlayerController* Controller = World->GetFirstPlayerController();
			const APDPlayerState* State = Controller ? Controller->GetPlayerState<APDPlayerState>() : nullptr;
			const UPDInventoryComponent* Inventory = State ? State->GetInventoryComponent() : nullptr;
			if (State && State->HasAuthority() && Inventory)
			{
				bAccepted = Profile->CommitConfirmedItems(Inventory->MakeSnapshot(), Inventory, Error);
			}
			else
			{
				Error = TEXT("Capture는 서버의 로컬 플레이어만 사용할 수 있습니다. 실제 탈출 저장과는 별개인 시험 기능입니다.");
			}
		}
		else if (Args.Num() == 1 && Args[0].Equals(TEXT("Status"), ESearchCase::IgnoreCase))
		{
			const FPDProfileData Data = Profile->GetProfile();
			UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Status: HasProfile=%d Slot=%s Revision=%lld Dirty=%d Busy=%d RetryPending=%d RetryAttempt=%d Items=%d Inventory=%d Equipment=%d Stash=%d SafePocket=%d ActiveRaid=%s ResolvedRaid=%s RaidRecovered=%d"),
				Profile->HasProfile(), *Profile->GetSelectedSlotName(), Data.ProfileRevision, Profile->IsDirty(), Profile->IsBusy(),
				Profile->IsSaveRetryPending(), Profile->GetSaveRetryAttempt(),
				Data.bHasItemSnapshot, Data.Items.Inventory.Num(), Data.Items.Equipment.Num(), Data.Items.Stash.Num(),
				Data.Items.SafePocket.Num(),
				*Data.ActiveRaidId.ToString(), *Data.ResolvedRaidId.ToString(), Profile->DidRecoverUnfinishedRaid());
			UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Progress: Schema=%d Money=%lld NPCRevision=%lld Accepted=%d Completed=%d ItemUnlocks=%d Services=%d Regions=%d Research=%d LastAbility=%s LastSavedAtUtc=%s"),
				Data.NPCProgress.SchemaVersion, Data.NPCProgress.Money, Data.NPCProgress.Revision,
				Data.NPCProgress.AcceptedQuests.Num(), Data.NPCProgress.CompletedQuests.Num(), Data.NPCProgress.UnlockedItems.Num(),
				Data.NPCProgress.UnlockedServices.Num(), Data.NPCProgress.UnlockedRegions.Num(), Data.NPCProgress.ResearchLevels.Num(),
				*Data.LastSelectedAbility.ToString(), *Profile->GetLastSavedAtUtc().ToIso8601());
			return;
		}
		else
		{
			Error = Usage;
		}
		UE_LOG(LogPDSession, Display, TEXT("PD.Profile: Accepted=%d Error=%s"), bAccepted, *Error);
	}

	FAutoConsoleCommandWithWorldAndArgs Command(TEXT("PD.Profile"),
		TEXT("개발용 개인 프로필 생성, 로드, 스냅샷 추출, 저장 및 상태 조회"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Execute));
}

#endif
