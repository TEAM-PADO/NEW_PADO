#pragma once

#include "CoreMinimal.h"
#include "GameFramework/OnlineSession.h"
#include "PDOnlineSession.generated.h"

/** 정거장 접속 전 실패만 GameFlow에 위임하며 일반 연결 종료는 엔진 기본 처리를 유지합니다. */
UCLASS()
class PADO_API UPDOnlineSession : public UOnlineSession
{
	GENERATED_BODY()

public:
	virtual void HandleDisconnect(UWorld* World, UNetDriver* NetDriver) override;
};
