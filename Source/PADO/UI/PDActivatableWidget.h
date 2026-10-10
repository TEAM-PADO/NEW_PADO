#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "UI/Enum/PDUIInputMode.h"
#include "PDActivatableWidget.generated.h"

class UPDUITheme;

/** Base class for every PADO screen pushed onto a UI layer. */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDActivatableWidget : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;

	/** Input config CommonUI applies while a screen with the given mode is active. */
	static FUIInputConfig MakeInputConfig(EPDUIInputMode InInputMode, EMouseCaptureMode InGameMouseCaptureMode);

	const TSoftObjectPtr<UPDUITheme>& GetThemeOverride() const { return ThemeOverride; }

protected:
	virtual void NativePreConstruct() override;

	/** 끄면 이 화면의 글자·배경에 UI 테마를 적용하지 않고 WBP에서 정한 모양을 그대로 쓴다. 안의 버튼 등 부품은 각자 테마를 따른다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Theme")
	bool bApplyUITheme = true;

	/** 지정하면 이 화면과 안의 부품은 프로젝트 기본 테마 대신 이 테마를 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Theme")
	TSoftObjectPtr<UPDUITheme> ThemeOverride;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Input")
	EPDUIInputMode InputMode = EPDUIInputMode::Menu;

	/** Mouse capture used while this screen still passes input to the game. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Input", meta = (EditCondition = "InputMode != EPDUIInputMode::Menu"))
	EMouseCaptureMode GameMouseCaptureMode = EMouseCaptureMode::CapturePermanently;
};
