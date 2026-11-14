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
	NativeOnCurrentTextStyleChanged();
}

void UPDButtonBase::NativeOnCurrentTextStyleChanged()
{
	Super::NativeOnCurrentTextStyleChanged();
	if (bUseStyleTextColor && Text_Label)
		if (const auto* TextStyle = GetCurrentTextStyle()) Text_Label->SetColorAndOpacity(FSlateColor(TextStyle->Color));
}

void UPDButtonBase::NativeOnHovered()
{
	Super::NativeOnHovered();
	if (bUseAuthoredInteractionFx) AccentMotion.SetItemState(*this, GetSelected(), true, true);
}

int32 UPDButtonBase::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Elements, const int32 Layer, const FWidgetStyle& WidgetStyle, const bool bParentEnabled) const
{
	if (bUseAuthoredInteractionFx && InteractionCornerRatio > 0.f)
		if (auto* Image = Cast<UImage>(GetWidgetFromName(TEXT("FX_Interaction"))))
			if (Image->IsVisible())
				if (auto* Material = Image->GetDynamicMaterial())
					Material->SetScalarParameterValue(TEXT("CornerRadius"), Geometry.GetAbsoluteSize().Y * InteractionCornerRatio);
	return Super::NativePaint(Args, Geometry, CullingRect, Elements, Layer, WidgetStyle, bParentEnabled);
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
	bInteractionFocus = true;
	if (bUseAuthoredInteractionFx) AccentMotion.SetItemState(*this, GetSelected(), true, true);
}

void UPDButtonBase::NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnRemovedFromFocusPath(InFocusEvent);
	bInteractionFocus = false;
	if (bUseAuthoredInteractionFx) AccentMotion.SetItemState(*this, GetSelected(), IsHovered(), false);
}

void UPDButtonBase::SetQuestNotification(const EPDQuestMarker Marker)
{
	const uint8 State = static_cast<uint8>(Marker);
	if (QuestNotificationState == State) return;
	auto* Image = Cast<UImage>(GetWidgetFromName(TEXT("FX_QuestNotification")));
	if (!Image) return;
	if (QuestNotificationState == 0) QuestNotificationOriginalToolTip = GetToolTipText();
	QuestNotificationState = State;
	Image->SetVisibility(Marker == EPDQuestMarker::None ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (auto* Material = Image->GetDynamicMaterial())
		Material->SetScalarParameterValue(TEXT("Ready"), Marker == EPDQuestMarker::Ready ? 1.f : 0.f);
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
