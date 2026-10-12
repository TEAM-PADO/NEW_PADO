// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryPartWidget.h"

#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDInventoryPartWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	PDInventoryUI::ApplyTheme(*this);
}
