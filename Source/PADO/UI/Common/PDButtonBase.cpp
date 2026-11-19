// Copyright PADO. All Rights Reserved.

#include "UI/Common/PDButtonBase.h"

#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/NPC/Enum/PDQuestMarker.h"
#include "UI/Common/PDUITheme.h"

void UPDButtonBase::SetButtonText(const FText& InText)
{
	ButtonText = InText;
	RefreshButtonText();
}

void UPDButtonBase::NativePreConstruct()
{
	RefreshPresentationStyle();
	if (bApplyUITheme) UPDUITheme::Apply(this);
	RefreshButtonText();
	if (auto* Keycap = Cast<UBorder>(GetWidgetFromName(TEXT("Border_Shortcut"))))
		Keycap->SetVisibility(ShortcutKey.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (auto* KeyLabel = Cast<UTextBlock>(GetWidgetFromName(TEXT("Text_Shortcut"))))
		KeyLabel->SetText(ShortcutKey);
	Super::NativePreConstruct();
	if (InteractionMaterialOverride)
		if (auto* Image = Cast<UImage>(GetWidgetFromName(TEXT("FX_Interaction"))))
		{
			const auto* Dynamic = Cast<UMaterialInstanceDynamic>(Image->GetBrush().GetResourceObject());
			if (Image->GetBrush().GetResourceObject() != InteractionMaterialOverride &&
				(!Dynamic || Dynamic->Parent != InteractionMaterialOverride))
				Image->SetBrushFromMaterial(InteractionMaterialOverride);
		}
	if (bUseAuthoredInteractionFx) PDUIAccent::UseSurfaceGeometry(*this, TEXT("FX_Interaction"));
	NativeOnCurrentTextStyleChanged();
}

void UPDButtonBase::NativeOnCurrentTextStyleChanged()
{
	Super::NativeOnCurrentTextStyleChanged();
	if ((bUseStyleTextColor || bUseStyleTextFont) && Text_Label)
		if (const auto* TextStyle = GetCurrentTextStyle())
		{
			if (bUseStyleTextColor) Text_Label->SetColorAndOpacity(FSlateColor(TextStyle->Color));
			if (bUseStyleTextFont) Text_Label->SetFont(TextStyle->Font);
		}
}

void UPDButtonBase::NativeOnHovered()
{
	Super::NativeOnHovered();
	if (bUseAuthoredInteractionFx) AccentMotion.SetItemState(*this, GetSelected(), true, true);
}

int32 UPDButtonBase::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, const int32 Layer, const FWidgetStyle& WidgetStyle, const bool bParentEnabled) const
{
	const int32 Painted = Super::NativePaint(Args, Geometry, CullingRect, Elements, Layer, WidgetStyle, bParentEnabled);
	const auto* ButtonStyle = GetStyle();
	if (!bUseAuthoredInteractionFx || !ButtonStyle) return Painted;
	const bool bAttention = IsHovered() || bInteractionFocus;
	const FSlateBrush& Surface = GetSelected()
		? IsPressed() ? ButtonStyle->SelectedPressed : bAttention ? ButtonStyle->SelectedHovered : ButtonStyle->SelectedBase
		: IsPressed() ? ButtonStyle->NormalPressed : bAttention ? ButtonStyle->NormalHovered : ButtonStyle->NormalBase;
	return PDUIAccent::PaintSurface(*this, TEXT("FX_Interaction"), Geometry, Geometry, Surface, Elements,
		Painted, WidgetStyle, bParentEnabled && GetIsEnabled(), InteractionCornerRatio);
}

void UPDButtonBase::NativeOnUnhovered()
{
	Super::NativeOnUnhovered();
	if (bUseAuthoredInteractionFx) AccentMotion.SetItemState(*this, GetSelected(), bInteractionFocus, false);
}

void UPDButtonBase::NativeOnSelected(const bool bBroadcast)
{
	Super::NativeOnSelected(bBroadcast);
	if (bUseAuthoredInteractionFx) AccentMotion.SetItemState(*this, true, IsHovered() || bInteractionFocus, false);
}

void UPDButtonBase::NativeOnDeselected(const bool bBroadcast)
{
	Super::NativeOnDeselected(bBroadcast);
	if (bUseAuthoredInteractionFx) AccentMotion.SetItemState(*this, false, IsHovered() || bInteractionFocus, false);
}

void UPDButtonBase::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	bInteractionFocus = !bAccentNavigationFocusOnly || InFocusEvent.GetCause() == EFocusCause::Navigation;
	if (bUseAuthoredInteractionFx) AccentMotion.SetItemState(*this, GetSelected(), IsHovered() || bInteractionFocus, bInteractionFocus);
}

void UPDButtonBase::NativeOnEnabled()
{
	Super::NativeOnEnabled();
	if (bUseAuthoredInteractionFx) AccentMotion.SetItemState(*this, GetSelected(), IsHovered() || bInteractionFocus, false);
}

void UPDButtonBase::NativeOnDisabled()
{
	Super::NativeOnDisabled();
	if (bUseAuthoredInteractionFx) AccentMotion.Reset(*this);
}

void UPDButtonBase::NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnRemovedFromFocusPath(InFocusEvent);
	bInteractionFocus = false;
	if (bUseAuthoredInteractionFx) AccentMotion.SetItemState(*this, GetSelected(), IsHovered(), false);
}

void UPDButtonBase::SetQuestNotification(const EPDQuestMarker Marker, const bool bShowReadyAsDot)
{
	const uint8 State = static_cast<uint8>(Marker);
	const bool bShowCheck = Marker == EPDQuestMarker::Ready && !bShowReadyAsDot;
	if (QuestNotificationState == State && bQuestNotificationUsesCheck == bShowCheck) return;
	auto* Image = Cast<UImage>(GetWidgetFromName(TEXT("FX_QuestNotification")));
	if (!Image) return;
	if (QuestNotificationState == 0) QuestNotificationOriginalToolTip = GetToolTipText();
	QuestNotificationState = State;
	bQuestNotificationUsesCheck = bShowCheck;
	Image->SetVisibility(Marker == EPDQuestMarker::None ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (auto* Material = Image->GetDynamicMaterial())
		Material->SetScalarParameterValue(TEXT("Ready"), bShowCheck ? 1.f : 0.f);
	SetToolTipText(Marker == EPDQuestMarker::Ready
		? NSLOCTEXT("PADO.UI", "QuestNotification.Ready", "완료 보고 가능한 의뢰가 있습니다")
		: Marker == EPDQuestMarker::Available
		? NSLOCTEXT("PADO.UI", "QuestNotification.Available", "수락 가능한 의뢰가 있습니다") : QuestNotificationOriginalToolTip);
}

void UPDButtonBase::NativeDestruct()
{
	if (bUseAuthoredInteractionFx) AccentMotion.Reset(*this);
	SetQuestNotification(EPDQuestMarker::None);
	bInteractionFocus = false;
	Super::NativeDestruct();
}

void UPDButtonBase::SetPresentationStyle(TSubclassOf<UCommonButtonStyle> InStyle)
{
	if (!bCapturedAuthoredStyle)
	{
		AuthoredStyle = Style;
		bCapturedAuthoredStyle = true;
	}
	PresentationStyle = InStyle;
	RefreshPresentationStyle();
}

void UPDButtonBase::RefreshPresentationStyle()
{
	if (PresentationStyle)
	{
		SetStyle(PresentationStyle);
	}
	else if (bCapturedAuthoredStyle)
	{
		const TSubclassOf<UCommonButtonStyle> DefaultStyle = AuthoredStyle ? AuthoredStyle
			: bApplyUITheme ? UPDUITheme::Resolve(this)->ButtonStyle : nullptr;
		// SetStyle(nullptr) does not clear CommonUI's cached brushes. Use its base style when no preset exists.
		if (DefaultStyle) SetStyle(DefaultStyle);
		else SetStyle(UCommonButtonStyle::StaticClass());
	}
	else if (!Style && bApplyUITheme)
	{
		SetStyle(UPDUITheme::Resolve(this)->ButtonStyle);
	}
}

void UPDButtonBase::RefreshButtonText()
{
	if (Text_Label)
	{
		Text_Label->SetText(ButtonText);
	}
}
