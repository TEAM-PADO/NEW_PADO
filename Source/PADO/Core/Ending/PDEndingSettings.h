#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Core/Ending/PDEndingTypes.h"
#include "PDEndingSettings.generated.h"

class UMediaSource;
class UDataTable;

/**
 * 최종 보스 처치 뒤의 엔딩 영상·크레딧 설정입니다. 프로젝트 설정 > Game > PADO Ending에서 바꿉니다.
 * 흐름: 보스 처치(결과는 보이지 않게 저장) → 엔딩 영상 → 크레딧 영상(없으면 크레딧 테이블, 둘 다 없으면 건너뜀) → 메인 메뉴.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PADO Ending"))
class PADO_API UPDEndingSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPDEndingSettings();
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	/** 최종 보스 클리어 뒤 정거장 귀환 대신 엔딩을 재생합니다. 끄면 기존처럼 정거장으로 돌아갑니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Flow")
	bool bPlayEndingOnFinalBossClear = true;

	/** 엔딩 영상 미디어 소스(File Media Source)입니다. 파일은 Content/Movies 아래에 둬야 패키지에 포함됩니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Movie")
	TSoftObjectPtr<UMediaSource> EndingMovie;

	/** EndingMovie를 불러오지 못할 때 쓰는 예비 경로입니다. Content 폴더 기준 상대 경로입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Movie")
	FString FallbackMovieFile = TEXT("Movies/LS_Octo_v2.mp4");

	/** 엔딩 영상을 건너뛰려면 아무 키나 이 시간(초)만큼 누르고 있어야 합니다. 크레딧은 건너뛰지 않고 빨리 감습니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Skip", meta = (ClampMin = "0.2", ClampMax = "5.0", Units = "s"))
	float SkipHoldSeconds = 1.0f;

	/** 엔딩 영상 뒤에 재생하는 크레딧 영상입니다. 비우거나 열 수 없으면 아래 크레딧 테이블을 글자로 흘립니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Credits")
	TSoftObjectPtr<UMediaSource> CreditsMovie;

	/** CreditsMovie를 불러오지 못할 때 쓰는 예비 경로입니다. Content 폴더 기준 상대 경로이며, 비우면 예비 파일을 쓰지 않습니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Credits")
	FString FallbackCreditsMovieFile = TEXT("Movies/PADO_Ending_Credits_Music_2.mp4");

	/** 크레딧 중 아무 키나 누르고 있는 동안의 재생 배속입니다. 크레딧은 건너뛰지 않고 빨리 감기만 합니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Credits", meta = (ClampMin = "1.25", ClampMax = "16.0"))
	float CreditsFastForwardRate = 4.0f;

	/** 크레딧 영상이 없을 때 글자로 흘릴 크레딧 내용(행 구조: FPDCreditLine)입니다. 비어 있거나 행이 없으면 크레딧 단계를 건너뜁니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Credits", meta = (RequiredAssetDataTags = "RowStructure=/Script/PADO.PDCreditLine"))
	TSoftObjectPtr<UDataTable> CreditsTable;

	/** 크레딧이 위로 흐르는 속도(1080p 화면 기준 픽셀/초)입니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Credits", meta = (ClampMin = "10.0", ClampMax = "1000.0"))
	float CreditsScrollSpeed = 70.0f;

	/** 서버가 모든 플레이어의 엔딩 종료를 기다리는 최대 시간(초)입니다. 지나면 남은 사람도 메인 메뉴로 보냅니다. */
	UPROPERTY(Config, EditAnywhere, Category = "Flow", meta = (ClampMin = "10.0", ClampMax = "1800.0", Units = "s"))
	float ServerWaitTimeoutSeconds = 300.0f;

	/** 테이블 순서대로 크레딧 줄을 읽습니다. Spacer가 아닌데 글이 빈 줄은 뺍니다. */
	void LoadCreditLines(TArray<FPDCreditLine>& OutLines) const;
};
