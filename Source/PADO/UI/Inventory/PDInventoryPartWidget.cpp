// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDInventoryPartWidget.h"

#include "UI/Inventory/PDInventoryUIUtils.h"

void UPDInventoryPartWidget::ApplyPresentationAppearance()
{
	const auto& Presentation = PDInventoryUI::GetPresentation(this);
	Presentation.ApplyAppearance(*this);
	if (!bLimitSharedAppearanceToInventoryPresentation || Presentation.bUseSharedAppearance) SharedAppearance.Apply(*this);
}

void UPDInventoryPartWidget::NativeOnInitialized()
{
	ApplyPresentationAppearance();
	Super::NativeOnInitialized();
}

void UPDInventoryPartWidget::NativePreConstruct()
{
	ApplyPresentationAppearance();
	Super::NativePreConstruct();
}
