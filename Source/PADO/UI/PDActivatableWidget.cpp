#include "UI/PDActivatableWidget.h"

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
