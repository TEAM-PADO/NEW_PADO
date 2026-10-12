#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "PDUISettings.generated.h"

class UInputAction;
class UInputMappingContext;
class UPDPrimaryLayoutWidget;
class UPDUITheme;
class UCommonActivatableWidget;

/** Project-wide UI setup, shown under Project Settings > Game > PADO UI. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PADO UI"))
class PADO_API UPDUISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override;

	/** Root layout created for every local player. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout")
	TSoftClassPtr<UPDPrimaryLayoutWidget> PrimaryLayoutClass;

	/** Mapping context for UI actions such as confirm and back, added for every local player. */
	UPROPERTY(Config, EditAnywhere, Category = "Input")
	TSoftObjectPtr<UInputMappingContext> UIInputMapping;

	UPROPERTY(Config, EditAnywhere, Category = "Input")
	int32 UIInputMappingPriority = 1;

	UPROPERTY(Config, EditAnywhere, Category = "Presentation")
	TSoftObjectPtr<UPDUITheme> Theme;

	/** Only this map opens the frontend automatically; gameplay maps retain their input. */
	UPROPERTY(Config, EditAnywhere, Category = "FrontEnd")
	FName MainMenuMap = TEXT("L_MainMenu");

	UPROPERTY(Config, EditAnywhere, Category = "FrontEnd")
	TSoftClassPtr<UCommonActivatableWidget> MainMenuClass;

	UPROPERTY(Config, EditAnywhere, Category = "GameMenu")
	TSoftClassPtr<UCommonActivatableWidget> GameMenuClass;

	/** 정거장 맵에서 HUD 레이어에 띄우는 화면이다. 비우면 C++ 기본 화면(UPDStationHUDWidget)을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Station")
	TSoftClassPtr<UCommonActivatableWidget> StationHUDClass;

	/** 정거장에서 출격 준비 키로 여는 창이다. 비우면 C++ 기본 화면(UPDStationPrepWidget)을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Station")
	TSoftClassPtr<UCommonActivatableWidget> StationPrepClass;

	/** 출격 준비 창을 여는 입력이다. 비우면 /Game/PADO/UI/Input/IA_UI_StationPrep을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Station")
	TSoftObjectPtr<UInputAction> StationPrepAction;

	/** 거점 NPC가 여는 멀티플레이 창(방 만들기·참가)이다. 비우면 C++ 기본 화면(UPDMultiplayerWidget)을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Multiplayer")
	TSoftClassPtr<UCommonActivatableWidget> MultiplayerClass;

	/** 레이드 맵에서 전원이 로딩을 마칠 때까지 띄우는 화면이다. 비우면 C++ 기본 화면(UPDRaidLoadingWidget)을 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Raid")
	TSoftClassPtr<UCommonActivatableWidget> RaidLoadingClass;
};
