#include "Core/Session/PDOnlineSession.h"

#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Engine/GameInstance.h"

void UPDOnlineSession::HandleDisconnect(UWorld* World, UNetDriver* NetDriver)
{
	UGameInstance* Instance = GetTypedOuter<UGameInstance>();
	UPDGameFlowSubsystem* Flow = Instance ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (Flow && Flow->TryHandleStationJoinDisconnect(World, NetDriver))
	{
		/** 원래 월드를 보존한 실패 정리가 시작됐으므로 기본 ?closed 이동을 예약하지 않습니다. */
		return;
	}
	Super::HandleDisconnect(World, NetDriver);
}
