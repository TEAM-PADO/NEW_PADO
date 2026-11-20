#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "UI/Common/PDUIChrome.h"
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

	/** Keyboard, controller back and local back buttons all enter the same modal-first route. */
	bool RequestBack();
	bool HasTextInputFocus() const;
	/** Local popovers use this stack; CommonUI continues to own focus between whole screens. */
	void CapturePopupFocus();
	void RestorePopupFocus();

	const TSoftObjectPtr<UPDUITheme>& GetThemeOverride() const { return ThemeOverride; }
	const FPDUIChromeBindings& GetChromeAppearance() const { return ChromeAppearance; }

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual bool NativeOnHandleBackAction() override final;
	/** Screen-specific back behavior runs only after the top modal has handled the request. */
	virtual bool HandleScreenBackAction();
	virtual UPDActivatableWidget* GetLocalBackTarget() const { return nullptr; }
	/** Explicit roles for the current WBP's Designer widgets. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	FPDUIChromeBindings ChromeAppearance;

	/** 지정하면 이 화면과 안의 부품은 프로젝트 기본 테마 대신 이 테마를 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Theme")
	TSoftObjectPtr<UPDUITheme> ThemeOverride;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Input")
	EPDUIInputMode InputMode = EPDUIInputMode::Menu;

	/** Mouse capture used while this screen still passes input to the game. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Input", meta = (EditCondition = "InputMode != EPDUIInputMode::Menu"))
	EMouseCaptureMode GameMouseCaptureMode = EMouseCaptureMode::CapturePermanently;

private:
	UCommonActivatableWidget* FindModalBackTarget() const;
	bool TryHandleBackKey(const FKeyEvent& Event);
	TArray<TWeakPtr<SWidget>> PopupFocusHistory;
};
