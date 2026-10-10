// Copyright PADO. All Rights Reserved.

#include "UI/Common/PDUserWidget.h"

#include "UI/Common/PDUITheme.h"

void UPDUserWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (bApplyUITheme)
	{
		UPDUITheme::Apply(this);
	}
}
