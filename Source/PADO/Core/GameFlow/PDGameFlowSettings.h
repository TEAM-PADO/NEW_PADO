#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Core/GameFlow/Struct/PDRegionDefinition.h"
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
	/** 지역 키 중복·기본 지역 누락을 검사하며 오류를 임의의 맵으로 대체하지 않습니다. */
	bool ValidateRegions(FString& OutError) const;
	const FPDRegionDefinition* FindRegion(FName RegionId) const;
	/** 등록·제공 여부와 실제 월드 경로를 서버에서 검사합니다. 미제공 지역에는 사용하지 않습니다. */
	bool ResolveRegionMap(FName RegionId, FString& OutMap, FString& OutError) const;

	/** 지역 추가·맵 교체는 코드 분기 대신 이 설정으로 관리합니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Regions")
	TArray<FPDRegionDefinition> Regions;

	/** 새 세션의 기본 선택입니다. 맵 이름이 아닌 Regions의 키를 참조합니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Regions")
	FName DefaultRegionId;

	/** 세션 종료 후 각자가 돌아오며 방 생성·참가를 시작하는 로컬 메뉴 맵입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> MainMenuMap;

	/** 기존 UI 소스의 이행용 선언입니다. 코어 이동·복원에서는 더 이상 사용하지 않습니다. */
	UPROPERTY(Config, meta = (DeprecatedProperty, DeprecationMessage = "Use MainMenuMap. Personal bases are no longer used."))
	TSoftObjectPtr<UWorld> PersonalBaseMap;

	/** 세션 생성 또는 참가 후 여는 Listen Server 정거장 맵입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> StationMap;

	/** 기존 UI의 로딩 표시 호환용입니다. 실제 서버 출격은 선택 지역의 Level을 사용합니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> RaidMap;
};
