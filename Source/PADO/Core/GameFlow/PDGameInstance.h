#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "PDGameInstance.generated.h"

/** 게임 흐름은 기존 서브시스템에 두고 엔진 접속 실패 확장 지점만 연결합니다. */
UCLASS()
class PADO_API UPDGameInstance : public UGameInstance
{
	GENERATED_BODY()

public:
	/** Standalone과 PIE 모두에서 PADO의 접속 실패 처리 클래스를 사용합니다. */
	virtual TSubclassOf<UOnlineSession> GetOnlineSessionClass() override;
};
