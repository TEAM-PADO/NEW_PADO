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
	if (bApplyUITheme) PDInventoryUI::ApplyTheme(*this);
	// Explicit per-screen differences win over the optional generic theme.
	PDInventoryUI::GetPresentation(this).ApplyAppearance(*this);
	Super::NativePreConstruct();
}
