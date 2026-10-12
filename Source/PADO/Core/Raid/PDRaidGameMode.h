#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "PDRaidGameMode.generated.h"

/** 레이드의 전원 맵 로딩과 파티 귀환을 조율하는 서버 규칙입니다. */
UCLASS()
class PADO_API APDRaidGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	APDRaidGameMode();

	/** 레이드와 로딩 중에는 새 연결을 허용하지 않습니다. */
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void PostSeamlessTravel() override;
	/** 새 PlayerState가 구성된 뒤 서버 세션 스냅샷을 복원합니다. */
	virtual void HandleSeamlessTravelPlayer(AController*& Controller) override;
	virtual bool ReadyToStartMatch_Implementation() override;

	/** 결과 확정 및 저장 연동 후 호출할 서버 전용 파티 귀환 진입점입니다. */
	bool TryReturnPartyToStation(FString& OutError);

	/** 원래 레이드 월드가 남은 이동 실패에서 재시도를 허용합니다. */
	void RestoreAfterTravelFailure();

protected:
	virtual void HandleMatchHasStarted() override;

private:
	/** PostSeamlessTravel 전체 순회가 끝나기 전의 일시적인 0명 집계를 제외합니다. */
	bool bSeamlessPlayersInitialized = false;
	bool bReturnRequested = false;
};
