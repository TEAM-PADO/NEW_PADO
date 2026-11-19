#include "UI/PDActivatableWidget.h"

#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "InputCoreTypes.h"

namespace
{
	bool IsWithinWidget(TSharedPtr<SWidget> Child, const TSharedPtr<SWidget>& Root)
	{
		if (!Root) return false;
		while (Child)
		{
			if (Child == Root) return true;
			Child = Child->GetParentWidget();
		}
		return false;
	}

	bool IsAvailableWithinWidget(TSharedPtr<SWidget> Child, const TSharedPtr<SWidget>& Root)
	{
		while (Child && Root)
		{
			if (!Child->IsEnabled() || !Child->GetVisibility().IsVisible()) return false;
			if (Child == Root) return true;
			Child = Child->GetParentWidget();
		}
		return false;
	}
}

bool UPDActivatableWidget::RequestBack()
{
	return NativeOnHandleBackAction();
}

UCommonActivatableWidget* UPDActivatableWidget::FindModalBackTarget() const
{
	const auto* Player = GetOwningLocalPlayer();
	const auto* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	const auto* Layout = UI ? UI->GetPrimaryLayout() : nullptr;
	for (const auto Layer : {EPDUILayer::Modal, EPDUILayer::Overlay})
	{
		const auto* Stack = Layout ? Layout->GetLayerStack(Layer) : nullptr;
		auto* Top = Stack ? Stack->GetActiveWidget() : nullptr;
		if (!Top || !Top->IsActivated()) continue;
		if (Top == this || IsWithinWidget(GetCachedWidget(), Top->GetCachedWidget())) break;
		return Top;
	}
	auto* Local = GetLocalBackTarget();
	return Local && Local != this && Local->IsActivated() ? Local : nullptr;
}

bool UPDActivatableWidget::NativeOnHandleBackAction()
{
	if (auto* Modal = FindModalBackTarget())
	{
		if (auto* Screen = Cast<UPDActivatableWidget>(Modal)) Screen->RequestBack();
		return true; // A modal that refuses back still protects every screen below it.
	}
	return HandleScreenBackAction();
}

bool UPDActivatableWidget::HandleScreenBackAction()
{
	return Super::NativeOnHandleBackAction();
}

FReply UPDActivatableWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	return TryHandleBackKey(Event) ? FReply::Handled() : Super::NativeOnPreviewKeyDown(Geometry, Event);
}

FReply UPDActivatableWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	return TryHandleBackKey(Event) ? FReply::Handled() : Super::NativeOnKeyDown(Geometry, Event);
}

bool UPDActivatableWidget::TryHandleBackKey(const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape && bIsBackHandler)
	{
		if (!Event.IsRepeat()) RequestBack();
		return true;
	}
	return false;
}

bool UPDActivatableWidget::HasTextInputFocus() const
{
	const auto* Player = GetOwningLocalPlayer();
	const auto User = Player ? Player->GetSlateUser() : nullptr;
	if (!User) return false;
	auto Focus = User->GetFocusedWidget();
	if (!IsWithinWidget(Focus, GetCachedWidget())) return false;
	while (Focus && Focus != GetCachedWidget())
	{
		if (Focus->GetTypeAsString().Contains(TEXT("EditableText"))) return true;
		Focus = Focus->GetParentWidget();
	}
	return false;
}

void UPDActivatableWidget::CapturePopupFocus()
{
	const auto* Player = GetOwningLocalPlayer();
	const auto User = Player ? Player->GetSlateUser() : nullptr;
	const auto Focus = User ? User->GetFocusedWidget() : nullptr;
	PopupFocusHistory.Add(IsWithinWidget(Focus, GetCachedWidget()) ? Focus : nullptr);
}

void UPDActivatableWidget::RestorePopupFocus()
{
	if (PopupFocusHistory.IsEmpty()) return;
	const auto Focus = PopupFocusHistory.Pop().Pin();
	if (!IsActivated() || !FSlateApplication::IsInitialized() || FindModalBackTarget()) return;
	const auto* Player = GetOwningLocalPlayer();
	const auto User = Player ? Player->GetSlateUser() : nullptr;
	if (!User) return;
	if (IsAvailableWithinWidget(Focus, GetCachedWidget()))
		FSlateApplication::Get().SetUserFocus(User->GetUserIndex(), Focus, EFocusCause::SetDirectly);
	else if (auto* Fallback = NativeGetDesiredFocusTarget()) Fallback->SetUserFocus(GetOwningPlayer());
}

void UPDActivatableWidget::NativeOnDeactivated()
{
	PopupFocusHistory.Reset();
	Super::NativeOnDeactivated();
}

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
