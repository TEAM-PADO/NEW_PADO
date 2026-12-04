#include "Character/PDPlayerController.h"

#include "Core/Raid/PDRaidGameMode.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "PADO.h"
#include "UI/Ending/PDEndingWidget.h"
#include "UI/PDUISubsystem.h"
#include "HAL/IConsoleManager.h"

void APDPlayerController::ClientPlayRaidEnding_Implementation(FGuid EndingRaidId)
{
	ClearRaidExtractionCinematic();
	UPDUISubsystem* UI = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UPDUISubsystem>() : nullptr;
	UPDEndingWidget* Ending = UI ? UI->PresentRaidEnding() : nullptr;
	UE_LOG(LogPDSession, Display, TEXT("PD.Ending.Client: Raid=%s Shown=%d"), *EndingRaidId.ToString(EGuidFormats::Digits), Ending != nullptr);
	if (!Ending)
	{
		/** 화면을 띄우지 못해도 파티 전체가 이 플레이어를 기다리지 않게 바로 종료를 알립니다. */
		ServerNotifyRaidEndingFinished(EndingRaidId);
		return;
	}
	Ending->OnFinished.AddWeakLambda(this, [this, EndingRaidId] { ServerNotifyRaidEndingFinished(EndingRaidId); });
	Ending->StartEnding();
}

void APDPlayerController::ServerNotifyRaidEndingFinished_Implementation(FGuid EndingRaidId)
{
	if (APDRaidGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<APDRaidGameMode>() : nullptr)
	{
		Mode->NotifyRaidEndingFinished(this, EndingRaidId);
	}
}

#if !UE_BUILD_SHIPPING
/** 개발용: 어느 맵에서든 로컬 화면에만 엔딩(영상 → 크레딧)을 띄웁니다. 서버 흐름·저장은 바꾸지 않습니다. */
static FAutoConsoleCommandWithWorld GPDEndingPreviewCommand(
	TEXT("PD.Ending.Preview"),
	TEXT("로컬 화면에 최종 보스 엔딩(영상 → 크레딧)을 미리 재생합니다. 서버 흐름·저장은 바꾸지 않습니다."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (!World)
		{
			return;
		}
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (APDPlayerController* Controller = Cast<APDPlayerController>(It->Get()); Controller && Controller->IsLocalController())
			{
				Controller->ClientPlayRaidEnding_Implementation(FGuid());
				return;
			}
		}
	}));
#endif
