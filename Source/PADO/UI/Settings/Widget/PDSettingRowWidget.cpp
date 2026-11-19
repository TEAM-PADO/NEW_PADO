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
	bRowHovered = true;
	if (Item) OnInspected.Broadcast(Item);
	RefreshHighlight();
}

void UPDSettingRowWidget::NativeDestruct()
{
	bRowHovered = bRowFocused = false;
	RefreshHighlight();
	Super::NativeDestruct();
}

void UPDSettingRowWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);
	bRowHovered = false;
	RefreshHighlight();
}

void UPDSettingRowWidget::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	bRowFocused = !bAccentNavigationFocusOnly || InFocusEvent.GetCause() == EFocusCause::Navigation;
	if (Item) OnInspected.Broadcast(Item);
	RefreshHighlight();
}

void UPDSettingRowWidget::NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnRemovedFromFocusPath(InFocusEvent);
	bRowFocused = false;
	RefreshHighlight();
}

void UPDSettingRowWidget::RefreshHighlight()
{
	if (Frame_Row) Frame_Row->SetHighlighted(GetIsEnabled() && (bRowHovered || bRowFocused));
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
	// The contextual panel already owns editable-row explanations.
	SetToolTipText(Item->IsEditable() ? FText::GetEmpty() : Item->GetDisabledReason());
	RefreshHighlight();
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
