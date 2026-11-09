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
	bool ShouldApplyUITheme() const { return bApplyUITheme; }

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeOnActivated() override;
	/** One theme pass per screen; specialized screens can supply their own rules. */
	virtual void ApplyUITheme();

	/** 기본 디자인은 WBP에서 정한다. 켠 화면만 공통 테마의 글자·색·배경을 사용한다. 크기·여백과 자식 부품의 테마 선택은 바꾸지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Theme")
	bool bApplyUITheme = false;

	/** 지정하면 이 화면과 안의 부품은 프로젝트 기본 테마 대신 이 테마를 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Theme")
	TSoftObjectPtr<UPDUITheme> ThemeOverride;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Input")
	EPDUIInputMode InputMode = EPDUIInputMode::Menu;

	/** Mouse capture used while this screen still passes input to the game. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Input", meta = (EditCondition = "InputMode != EPDUIInputMode::Menu"))
	EMouseCaptureMode GameMouseCaptureMode = EMouseCaptureMode::CapturePermanently;
};
