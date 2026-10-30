// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryPartWidget.h"

#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDInventoryPartWidget::NativePreConstruct()
{
	if (bApplyUITheme) PDInventoryUI::ApplyTheme(*this);
	Super::NativePreConstruct();
}
