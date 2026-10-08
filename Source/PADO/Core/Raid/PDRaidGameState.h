#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "PDRaidGameState.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDRaidStateChanged);

/** 엔진의 복제 MatchState를 재사용해 로딩, 진행, 이동 상태를 알립니다. */
UCLASS()
class PADO_API APDRaidGameState : public AGameState
{
	GENERATED_BODY()

public:
	/** UI는 현재 MatchState를 조회한 뒤 변경 알림을 구독합니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Raid")
	FPDRaidStateChanged OnRaidStateChanged;

protected:
	virtual void HandleMatchIsWaitingToStart() override;
	virtual void HandleMatchHasStarted() override;
	virtual void HandleLeavingMap() override;

private:
	/** 서버 변경과 클라이언트 복제에 같은 로컬 통지를 사용합니다. */
	void PublishRaidState();
};
