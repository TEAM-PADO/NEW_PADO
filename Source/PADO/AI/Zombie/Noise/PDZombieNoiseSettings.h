#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "PDZombieNoiseSettings.generated.h"

/** 레이드 시작 인원별 소음 좀비 누적 생성 한도. 모든 소음 구역이 같은 한도를 공유한다. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "소음 좀비 (Noise Zombies)"))
class PADO_API UPDZombieNoiseSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("PADO"); }

	UPROPERTY(Config, EditAnywhere, Category = "레이드 누적 생성 예산", meta = (DisplayName = "1인 레이드", ClampMin = "0"))
	int32 OnePlayerBudget = 4;

	UPROPERTY(Config, EditAnywhere, Category = "레이드 누적 생성 예산", meta = (DisplayName = "2인 레이드", ClampMin = "0"))
	int32 TwoPlayerBudget = 6;

	UPROPERTY(Config, EditAnywhere, Category = "레이드 누적 생성 예산", meta = (DisplayName = "3인 레이드", ClampMin = "0"))
	int32 ThreePlayerBudget = 8;

	UPROPERTY(Config, EditAnywhere, Category = "레이드 누적 생성 예산", meta = (DisplayName = "4인 레이드", ClampMin = "0"))
	int32 FourPlayerBudget = 10;
};
