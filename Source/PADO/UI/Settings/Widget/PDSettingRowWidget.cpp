// Copyright PADO. All Rights Reserved.

#include "UI/Settings/Widget/PDSettingRowWidget.h"

#include "CommonTextBlock.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Settings/ViewModel/PDSettingItemViewModel.h"
#include "UI/Settings/Widget/PDSettingRowFrameWidget.h"

void UPDSettingRowWidget::NativePreConstruct()
{
	if (bApplyUITheme) UPDUITheme::Apply(this);
	Super::NativePreConstruct();
}

void UPDSettingRowWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);
	if (Item) OnInspected.Broadcast(Item);
}

void UPDSettingRowWidget::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	if (Item) OnInspected.Broadcast(Item);
}

void UPDSettingRowWidget::SetItem(UPDSettingItemViewModel* InItem)
{
	if (Item)
	{
		Item->OnStateChanged.Remove(StateChangedHandle);
		StateChangedHandle.Reset();
	}

	Item = InItem;
	if (Item)
	{
		StateChangedHandle = Item->OnStateChanged.AddUObject(this, &ThisClass::HandleItemStateChanged);
		HandleItemStateChanged(Item);
	}
}

void UPDSettingRowWidget::RefreshFromItem()
{
	if (Frame_Row)
	{
		Frame_Row->SetLabel(Item->GetDisplayName());
	}
	else if (Text_Label)
	{
		Text_Label->SetText(Item->GetDisplayName());
	}

	SetIsEnabled(Item->IsEditable());
	SetToolTipText(Item->GetDisabledReason());
	if (Item->IsEditable()) SetToolTipText(Item->GetDescription());
}

void UPDSettingRowWidget::HandleItemStateChanged(UPDSettingItemViewModel* ChangedItem)
{
	if (!Item || ChangedItem != Item)
	{
		return;
	}

	TGuardValue<bool> RefreshGuard(bIsRefreshing, true);
	RefreshFromItem();
}
