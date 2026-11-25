// Copyright PADO. All Rights Reserved.

#include "UI/Settings/Widget/PDSettingKeyBindingRowWidget.h"

#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Settings/ViewModel/PDSettingKeyBindingViewModel.h"

UWidget* UPDSettingKeyBindingRowWidget::GetFocusTarget() const
{
	return Button_Key;
}

void UPDSettingKeyBindingRowWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Button_Key->OnClicked().AddUObject(this, &ThisClass::HandleKeyClicked);
}

void UPDSettingKeyBindingRowWidget::RefreshFromItem()
{
	Super::RefreshFromItem();

	if (const UPDSettingKeyBindingViewModel* KeyItem = Cast<UPDSettingKeyBindingViewModel>(GetItem()))
	{
		const FKey Key = KeyItem->GetKey();
		const bool bShowGlyph = KeyGlyph && Key.IsValid();
		if (KeyGlyph)
		{
			KeyGlyph->SetVisibility(bShowGlyph ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			if (bShowGlyph) KeyGlyph->SetKey(Key);
		}
		Button_Key->SetButtonText(bShowGlyph ? FText::GetEmpty() : KeyItem->GetKeyText());
		Button_Key->SetToolTipText(KeyItem->GetKeyText());
	}
}

void UPDSettingKeyBindingRowWidget::HandleKeyClicked()
{
	if (UPDSettingKeyBindingViewModel* KeyItem = Cast<UPDSettingKeyBindingViewModel>(GetItem()))
	{
		KeyItem->RequestKeyCapture();
	}
}
