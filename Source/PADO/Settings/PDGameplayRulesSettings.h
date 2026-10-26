// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "PDGameplayRulesSettings.generated.h"

class UPDUserValueRules;

/** 게임 규칙 데이터의 위치를 정하는 프로젝트 설정이다. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PADO Gameplay Rules"))
class PADO_API UPDGameplayRulesSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPDGameplayRulesSettings();

	/** 쓰는 사람의 속성(연구 등)이 어떤 분류의 어떤 값에 붙는지 정한 에셋이다. */
	UPROPERTY(Config, EditAnywhere, Category = "Rules")
	TSoftObjectPtr<UPDUserValueRules> UserValueRules;
};
