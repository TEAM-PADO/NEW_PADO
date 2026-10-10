#include "Core/Profile/PDProfileSubsystem.h"

#if !UE_BUILD_SHIPPING

#include "Character/PDPlayerState.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/PDInventoryComponent.h"
#include "PADO.h"

namespace PDProfileDebug
{
	/** 개발 콘솔의 인자 검증 및 실행 결과를 기존 세션 로그로 출력합니다. */
	void Execute(const TArray<FString>& Args, UWorld* World)
	{
		UPDProfileSubsystem* Profile = World && World->GetGameInstance()
			? World->GetGameInstance()->GetSubsystem<UPDProfileSubsystem>() : nullptr;
		if (!Profile || Args.IsEmpty())
		{
			UE_LOG(LogPDSession, Display, TEXT("PD.Profile <Create|Load> <OwnerId> <SlotId> / <Save|Capture|Status>"));
			return;
		}
		FString Error;
		bool bAccepted = false;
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
			bAccepted = Profile->RequestSave(Error) > 0;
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
			UE_LOG(LogPDSession, Display, TEXT("PD.Profile.Status: HasProfile=%d Slot=%s Revision=%lld Dirty=%d Busy=%d Items=%d Inventory=%d Equipment=%d Stash=%d"),
				Profile->HasProfile(), *Profile->GetSelectedSlotName(), Data.ProfileRevision, Profile->IsDirty(), Profile->IsBusy(),
				Data.bHasItemSnapshot, Data.Items.Inventory.Num(), Data.Items.Equipment.Num(), Data.Items.Stash.Num());
			return;
		}
		else
		{
			Error = TEXT("PD.Profile <Create|Load> <OwnerId> <SlotId> / <Save|Capture|Status>");
		}
		UE_LOG(LogPDSession, Display, TEXT("PD.Profile: Accepted=%d Error=%s"), bAccepted, *Error);
	}

	FAutoConsoleCommandWithWorldAndArgs Command(TEXT("PD.Profile"),
		TEXT("개발용 개인 프로필 생성, 로드, 스냅샷 추출, 저장 및 상태 조회"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Execute));
}

#endif
