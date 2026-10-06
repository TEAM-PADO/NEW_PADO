#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "UI/Enum/PDUIInputMode.h"
#include "PDActivatableWidget.generated.h"

/** Base class for every PADO screen pushed onto a UI layer. */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDActivatableWidget : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;

	/** Input config CommonUI applies while a screen with the given mode is active. */
	static FUIInputConfig MakeInputConfig(EPDUIInputMode InInputMode, EMouseCaptureMode InGameMouseCaptureMode);

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Input")
	EPDUIInputMode InputMode = EPDUIInputMode::Menu;

	/** Mouse capture used while this screen still passes input to the game. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Input", meta = (EditCondition = "InputMode != EPDUIInputMode::Menu"))
	EMouseCaptureMode GameMouseCaptureMode = EMouseCaptureMode::CapturePermanently;
};
