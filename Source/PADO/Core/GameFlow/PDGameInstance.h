#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "PDGameInstance.generated.h"

/** 게임 흐름은 기존 서브시스템에 두고 외부 참가 인자와 엔진 접속 실패 확장 지점만 처리합니다. */
UCLASS()
class PADO_API UPDGameInstance : public UGameInstance
{
	GENERATED_BODY()

public:
	/** 외부 참가 인자를 제거한 뒤 기존 서브시스템과 게임 초기화를 그대로 실행합니다. */
	virtual void Init() override;

	/** Standalone과 PIE 모두에서 PADO의 접속 실패 처리 클래스를 사용합니다. */
	virtual TSubclassOf<UOnlineSession> GetOnlineSessionClass() override;

private:
	friend class FPDExternalJoinCommandLineTest;
	/** Steam 참가 인자와 해당 값만 제거하고 맵·인증·테스트 인자의 원래 인용부호는 보존합니다. */
	static FString RemoveExternalJoinArguments(const TCHAR* CommandLine);
};
