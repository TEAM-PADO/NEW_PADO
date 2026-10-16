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
		Button_Key->SetButtonText(KeyItem->GetKey().IsValid() ? FText::GetEmpty() : KeyItem->GetKeyText());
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

int32 UPDSettingKeyBindingRowWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
 const int32 Layer = Super::NativePaint(Args, Geometry, CullingRect, Out, LayerId, Style, bParentEnabled);
 const UPDSettingKeyBindingViewModel* KeyItem = Cast<UPDSettingKeyBindingViewModel>(GetItem());
 if (!Button_Key || !KeyItem || !KeyItem->GetKey().IsValid()) return Layer;
 const FGeometry& ButtonGeometry = Button_Key->GetCachedGeometry();
 const FVector2D TopLeft = Geometry.AbsoluteToLocal(ButtonGeometry.LocalToAbsolute(FVector2D::ZeroVector));
 const FVector2D BottomRight = Geometry.AbsoluteToLocal(ButtonGeometry.LocalToAbsolute(ButtonGeometry.GetLocalSize()));
 const FVector2D Available = BottomRight - TopLeft;
 if (Available.X <= 4.f || Available.Y <= 4.f) return Layer;
 const float Height = FMath::Min(28.f, Available.Y - 4.f);
 const FVector2D Size = PDInputKey::Measure(KeyItem->GetKey(), Height);
 const float Scale = FMath::Min(1.f, (Available.X - 4.f) / Size.X);
 PDInputKey::Draw(Out, Layer + 1, Geometry, (TopLeft + (Available - Size * Scale) * .5f) / Scale, KeyItem->GetKeyText(), Height, Scale, KeyItem->GetKey());
 return Layer + 2;
}
