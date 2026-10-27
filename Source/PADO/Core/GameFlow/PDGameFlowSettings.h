#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Core/GameFlow/Struct/PDRegionDefinition.h"
#include "PDGameFlowSettings.generated.h"

class UWorld;
class ITargetPlatform;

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
	/** 필수 자원의 경로·개수·패키지 존재를 검사하고 중복을 제거합니다. 실제 객체 존재는 비동기 완료 후 검사합니다. */
	bool ResolveRegionAssets(FName RegionId, TArray<FSoftObjectPath>& OutAssets, FString& OutError) const;
	/** 서버의 선택 ID와 실제 월드를 대조합니다. 선택 문맥이 없을 때만 유일하게 일치하는 지역을 찾습니다. */
	bool ResolveWorldRegion(const UWorld* World, FName PreferredRegionId, FName& OutRegionId, FString& OutError) const;
	/** 기존 지역 검사를 재사용해 제공 지역과 메뉴·캠프의 설정 오류를 모읍니다. 미제공 지역의 빈 경로는 허용합니다. */
	bool ValidateConfiguration(TArray<FText>& OutErrors) const;
#if WITH_EDITOR
	/** @brief 기존 설정 검사와 Packaging 제외 규칙을 확인하고 메뉴·캠프·제공 지역의 배포 패키지를 중복 없이 수집합니다. */
	bool GetCookPackages(TArray<FName>& OutPackages, TArray<FText>& OutErrors) const;
	/** @brief 엔진의 기본 쿠킹·Asset Manager 결과에 지역 패키지만 추가하며 기존 포함·제외 목록을 덮어쓰지 않습니다. */
	static void AppendCookPackages(TConstArrayView<const ITargetPlatform*> TargetPlatforms, TArray<FName>& PackagesToCook, TArray<FName>& PackagesToNeverCook);
	/** 에디터의 에셋 검사에서 같은 설정 규칙을 사용합니다. 맵 전체를 동기 로드하지 않습니다. */
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

	/** @brief 지역과 무관하게 문자열 경로로 사용하는 공통 데이터의 배포 목록입니다. 쿠킹에만 포함하며 사전 로딩하지 않습니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Packaging")
	TArray<TSoftObjectPtr<UObject>> CommonCookAssets;

	/** 지역 추가·맵 교체는 코드 분기 대신 이 설정으로 관리합니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Regions")
	TArray<FPDRegionDefinition> Regions;

	/** 새 세션의 기본 선택입니다. 맵 이름이 아닌 Regions의 키를 참조합니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Regions")
	FName DefaultRegionId;

	/** 전원 이동·프로필 준비 후 필수 자원 준비 응답을 기다리는 최대 초입니다. 실패 시 기존 나가기 흐름을 사용합니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Loading", meta = (ClampMin = "1.0", ClampMax = "600.0", Units = "s"))
	float RegionLoadTimeoutSeconds = 60.0f;

	/** 세션 종료 후 각자가 돌아오며 방 생성·참가를 시작하는 로컬 메뉴 맵입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> MainMenuMap;

	/** 세션 생성 또는 참가 후 여는 Listen Server 정거장 맵입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TSoftObjectPtr<UWorld> StationMap;

private:
	/** @brief 필수 로딩·외부 공유·공통 배포 목록의 경로·개수·패키지 검사를 공유합니다. 실제 객체는 동기 로드하지 않습니다. */
	bool ResolveAssetList(FName ContextId, TConstArrayView<TSoftObjectPtr<UObject>> Assets, TArray<FSoftObjectPath>& OutAssets, FString& OutError) const;
};
