// Copyright PADO. All Rights Reserved.

#include "UI/Settings/Widget/PDSettingRowFrameWidget.h"

#include "CommonTextBlock.h"
#include "UI/Common/PDUITheme.h"

void UPDSettingRowFrameWidget::NativePreConstruct()
{
	if (bApplyUITheme) UPDUITheme::Apply(this);
	Super::NativePreConstruct();
}

void UPDSettingRowFrameWidget::SetLabel(const FText& InLabel)
{
	Text_Label->SetText(InLabel);
}
