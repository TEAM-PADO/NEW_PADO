// Copyright PADO. All Rights Reserved.

#include "UI/Common/PDUserWidget.h"

void UPDUserWidget::NativePreConstruct()
{
	ChromeAppearance.Apply(*this);
	Super::NativePreConstruct();
}
