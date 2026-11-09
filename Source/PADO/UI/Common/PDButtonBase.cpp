// Copyright PADO. All Rights Reserved.

#include "UI/Common/PDButtonBase.h"

#include "CommonTextBlock.h"
#include "UI/Common/PDUITheme.h"

void UPDButtonBase::SetButtonText(const FText& InText)
{
	ButtonText = InText;
	RefreshButtonText();
}

void UPDButtonBase::NativePreConstruct()
{
	RefreshPresentationStyle();
	if (bApplyUITheme) UPDUITheme::Apply(this);
	RefreshButtonText();
	Super::NativePreConstruct();
	NativeOnCurrentTextStyleChanged();
}

void UPDButtonBase::NativeOnCurrentTextStyleChanged()
{
	Super::NativeOnCurrentTextStyleChanged();
	if (bUseStyleTextColor && Text_Label)
		if (const auto* TextStyle = GetCurrentTextStyle()) Text_Label->SetColorAndOpacity(FSlateColor(TextStyle->Color));
}

void UPDButtonBase::NativeOnHovered()
{
	Super::NativeOnHovered();
	if (bUseAuthoredInteractionFx) AccentMotion.SetTarget(*this, true, true);
}

void UPDButtonBase::NativeOnUnhovered()
{
	Super::NativeOnUnhovered();
	if (bUseAuthoredInteractionFx) AccentMotion.SetTarget(*this, GetSelected(), false);
}

void UPDButtonBase::NativeOnSelected(const bool bBroadcast)
{
	Super::NativeOnSelected(bBroadcast);
	if (bUseAuthoredInteractionFx) AccentMotion.SetTarget(*this, true, false);
}

void UPDButtonBase::NativeOnDeselected(const bool bBroadcast)
{
	Super::NativeOnDeselected(bBroadcast);
	if (bUseAuthoredInteractionFx) AccentMotion.SetTarget(*this, IsHovered(), false);
}

void UPDButtonBase::NativeDestruct()
{
	if (bUseAuthoredInteractionFx) AccentMotion.Reset(*this);
	Super::NativeDestruct();
}

void UPDButtonBase::SetPresentationStyle(TSubclassOf<UCommonButtonStyle> InStyle)
{
	if (!bCapturedAuthoredStyle)
	{
		AuthoredStyle = Style;
		bCapturedAuthoredStyle = true;
	}
	PresentationStyle = InStyle;
	RefreshPresentationStyle();
}

void UPDButtonBase::RefreshPresentationStyle()
{
	if (PresentationStyle)
	{
		SetStyle(PresentationStyle);
	}
	else if (bCapturedAuthoredStyle)
	{
		const TSubclassOf<UCommonButtonStyle> DefaultStyle = AuthoredStyle ? AuthoredStyle
			: bApplyUITheme ? UPDUITheme::Resolve(this)->ButtonStyle : nullptr;
		// SetStyle(nullptr) does not clear CommonUI's cached brushes. Use its base style when no preset exists.
		if (DefaultStyle) SetStyle(DefaultStyle);
		else SetStyle(UCommonButtonStyle::StaticClass());
	}
	else if (!Style && bApplyUITheme)
	{
		SetStyle(UPDUITheme::Resolve(this)->ButtonStyle);
	}
}

void UPDButtonBase::RefreshButtonText()
{
	if (Text_Label)
	{
		Text_Label->SetText(ButtonText);
	}
}
