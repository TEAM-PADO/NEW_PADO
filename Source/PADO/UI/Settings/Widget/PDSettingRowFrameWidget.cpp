// Copyright PADO. All Rights Reserved.

#include "UI/Settings/Widget/PDSettingRowFrameWidget.h"

#include "CommonTextBlock.h"
#include "UI/Common/PDUITheme.h"

void UPDSettingRowFrameWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	UPDUITheme::Apply(this);
}

void UPDSettingRowFrameWidget::SetLabel(const FText& InLabel)
{
	Text_Label->SetText(InLabel);
}
