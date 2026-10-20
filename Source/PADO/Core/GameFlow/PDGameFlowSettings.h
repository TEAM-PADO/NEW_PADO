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

	/** 세션 종료 후 각자가 돌아오며 방 생성·참가를 시작하는 로컬 메뉴 맵입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> MainMenuMap;

	/** 기존 UI 소스의 이행용 선언입니다. 코어 이동·복원에서는 더 이상 사용하지 않습니다. */
	UPROPERTY(Config, meta = (DeprecatedProperty, DeprecationMessage = "Use MainMenuMap. Personal bases are no longer used."))
	TSoftObjectPtr<UWorld> PersonalBaseMap;

	/** 세션 생성 또는 참가 후 여는 Listen Server 정거장 맵입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> StationMap;

	/** 전원 준비 후 파티 전체가 이동할 레이드 맵입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> RaidMap;
};
