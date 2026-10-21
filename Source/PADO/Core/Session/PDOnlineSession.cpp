#include "Core/Session/PDOnlineSession.h"

#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Engine/GameInstance.h"

void UPDOnlineSession::HandleDisconnect(UWorld* World, UNetDriver* NetDriver)
{
	UGameInstance* Instance = GetTypedOuter<UGameInstance>();
	UPDGameFlowSubsystem* Flow = Instance ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (Flow && (Flow->TryHandleStationJoinDisconnect(World, NetDriver) || Flow->TryHandleSessionDisconnect(World, NetDriver)))
	{
		/** 참가 실패 복구 또는 세션 단절 후 메뉴 복귀가 시작됐으므로 기본 ?closed 이동을 예약하지 않습니다. */
		return;
	}
	Super::HandleDisconnect(World, NetDriver);
}
