#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "PDGameFlowSettings.generated.h"

class UWorld;

/**
 * 게임 흐름 서브시스템이 사용하는 프로젝트 소유 맵 경로 설정입니다.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PADO Game Flow"))
class PADO_API UPDGameFlowSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override;

	/** 멀티플레이 세션 밖에서 여는 개인 거점 맵입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> PersonalBaseMap;

	/** 세션 생성 또는 참가 후 여는 Listen Server 정거장 맵입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> StationMap;

	/** 전원 준비 후 파티 전체가 이동할 레이드 맵입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> RaidMap;
};
