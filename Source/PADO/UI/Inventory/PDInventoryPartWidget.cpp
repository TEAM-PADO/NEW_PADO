// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryPartWidget.h"

#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDInventoryPartWidget::NativeOnInitialized()
{
	PDInventoryUI::GetPresentation(this).ApplyAppearance(*this);
	Super::NativeOnInitialized();
}

void UPDInventoryPartWidget::NativePreConstruct()
{
	PDInventoryUI::GetPresentation(this).ApplyAppearance(*this);
	if (bApplyUITheme) PDInventoryUI::ApplyTheme(*this);
	Super::NativePreConstruct();
}
