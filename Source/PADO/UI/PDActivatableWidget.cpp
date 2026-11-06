#include "UI/PDActivatableWidget.h"

#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDUIAuthoredLayout.h"

void UPDActivatableWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	PDUIAuthored::PlayMotion(*this, TEXT("ScreenEnter"));
}

void UPDActivatableWidget::NativePreConstruct()
{
	if (bApplyUITheme)
	{
		ApplyUITheme();
	}
	// Blueprint PreConstruct may refine the optional shared theme.
	Super::NativePreConstruct();
}

void UPDActivatableWidget::ApplyUITheme()
{
	UPDUITheme::Apply(this);
}

TOptional<FUIInputConfig> UPDActivatableWidget::GetDesiredInputConfig() const
{
	return MakeInputConfig(InputMode, GameMouseCaptureMode);
}

FUIInputConfig UPDActivatableWidget::MakeInputConfig(EPDUIInputMode InInputMode, EMouseCaptureMode InGameMouseCaptureMode)
{
	switch (InInputMode)
	{
	case EPDUIInputMode::Game:
		return FUIInputConfig(ECommonInputMode::Game, InGameMouseCaptureMode);
	case EPDUIInputMode::GameAndMenu:
		return FUIInputConfig(ECommonInputMode::All, InGameMouseCaptureMode);
	case EPDUIInputMode::Menu:
	default:
		return FUIInputConfig(ECommonInputMode::Menu, EMouseCaptureMode::NoCapture);
	}
}
