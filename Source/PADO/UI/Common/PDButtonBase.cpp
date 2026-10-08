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
	Super::NativePreConstruct();
	if (UPDUITheme::Resolve(this)->ButtonStyle) SetStyle(UPDUITheme::Resolve(this)->ButtonStyle);
	UPDUITheme::Apply(this);
	RefreshButtonText();
}

void UPDButtonBase::RefreshButtonText()
{
	if (Text_Label)
	{
		Text_Label->SetText(ButtonText);
	}
}
