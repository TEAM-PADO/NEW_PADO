#include "UI/Common/PDUIChrome.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"

namespace
{
	const FLinearColor* FindColor(const UPDUITheme& Theme, EPDUIChromeColor Role)
	{
		if (Role == EPDUIChromeColor::None) return nullptr;
		if (const FLinearColor* Color = Theme.ChromeColors.Find(Role)) return Color;
		return UPDUITheme::Get()->ChromeColors.Find(Role);
	}
}

void FPDUIChromeBindings::TintBrush(FSlateBrush& Brush, const FLinearColor* Fill, const FLinearColor* Outline)
{
	if (Fill) Brush.TintColor = Fill->CopyWithNewOpacity(Brush.TintColor.GetSpecifiedColor().A);
	if (Outline) Brush.OutlineSettings.Color = Outline->CopyWithNewOpacity(Brush.OutlineSettings.Color.GetSpecifiedColor().A);
}

TSubclassOf<UCommonButtonStyle> FPDUIChromeBindings::ResolveButton(const UWidget& Widget, EPDUIChromeButton Role)
{
	if (Role == EPDUIChromeButton::None) return nullptr;
	const UPDUITheme& Theme = *UPDUITheme::Resolve(&Widget);
	if (const auto* Style = Theme.ChromeButtonStyles.Find(Role)) return *Style;
	return UPDUITheme::Get()->ChromeButtonStyles.FindRef(Role);
}

FLinearColor FPDUIChromeBindings::ResolveColor(EPDUIChromeColor Role, const FLinearColor& Fallback, const UWidget* Widget)
{
	if (Role == EPDUIChromeColor::None) return Fallback;
	const FLinearColor* Shared = FindColor(*UPDUITheme::Resolve(Widget), Role);
	return Shared ? *Shared : Fallback;
}

FLinearColor FPDUIChromeSelection::Resolve(const UWidget& Widget, const FLinearColor& Fallback) const
{
	return bOverrideColor ? Color : FPDUIChromeBindings::ResolveColor(Role, Fallback, &Widget);
}

void FPDUIChromeBindings::Apply(UUserWidget& Widget) const
{
	if (!Widget.WidgetTree || Widgets.IsEmpty()) return;
	const UPDUITheme& OwnerTheme = *UPDUITheme::Resolve(&Widget);
	for (const FPDUIChromeBinding& Binding : Widgets)
	{
		const UWidgetTree* OwnerTree = Widget.WidgetTree;
		UWidget* Target = Widget.GetWidgetFromName(Binding.WidgetName);
		if (!Target)
		{
			// A WBP may explicitly assign a role to a control inside one of its composed WBPs.
			FString PartName;
			FString ControlName;
			if (Binding.WidgetName.ToString().Split(TEXT("."), &PartName, &ControlName))
			{
				auto* Part = Cast<UUserWidget>(Widget.GetWidgetFromName(FName(*PartName)));
				if (Part && Part->WidgetTree && Part->GetTypedOuter<UWidgetTree>() == OwnerTree)
				{
					OwnerTree = Part->WidgetTree;
					Target = Part->GetWidgetFromName(FName(*ControlName));
				}
			}
		}
		if (!Target || Target->GetTypedOuter<UWidgetTree>() != OwnerTree) continue;

		const UPDUITheme& Theme = OwnerTree == Widget.WidgetTree ? OwnerTheme : *UPDUITheme::Resolve(Target);
		const FLinearColor* Fill = FindColor(Theme, Binding.Fill);
		const FLinearColor* Outline = FindColor(Theme, Binding.Outline);
		if (auto* Border = Cast<UBorder>(Target); Border && (Fill || Outline || Binding.bUseDetailPanelMetrics))
		{
			FSlateBrush Brush = Border->Background;
			TintBrush(Brush, Fill, Outline);
			if (Binding.bUseDetailPanelMetrics)
			{
				const UPDUITheme& SharedTheme = *UPDUITheme::Get();
				Border->SetPadding(FMargin(FMath::Max(0.f, SharedTheme.DetailPanelPadding)));
				if (Brush.DrawAs == ESlateBrushDrawType::RoundedBox)
				{
					Brush.OutlineSettings.Width = FMath::Max(0.f, SharedTheme.DetailPanelOutlineWidth);
				}
			}
			Border->SetBrush(Brush);
		}
		else if (auto* Image = Cast<UImage>(Target); Image && (Fill || Outline))
		{
			FSlateBrush Brush = Image->GetBrush();
			TintBrush(Brush, Fill, Outline);
			Image->SetBrush(Brush);
		}
		else if (auto* Search = Cast<UEditableTextBox>(Target))
		{
			const FLinearColor* Focused = FindColor(Theme, Binding.FocusedOutline);
			if (!Fill && !Outline && !Focused) continue;
			// UE 5.8 Slate retains the address passed to SetWidgetStyle. Update the UMG-owned style in place.
			auto& Style = const_cast<FEditableTextBoxStyle&>(Search->GetWidgetStyle());
			TintBrush(Style.BackgroundImageNormal, Fill, Outline);
			TintBrush(Style.BackgroundImageHovered, Fill, Outline);
			TintBrush(Style.BackgroundImageFocused, Fill, Focused);
			TintBrush(Style.BackgroundImageReadOnly, Fill, Outline);
			Search->SetWidgetStyle(Style);
		}
		else if (auto* Text = Cast<UTextBlock>(Target))
		{
			if (const FLinearColor* Color = FindColor(Theme, Binding.Text))
			{
				Text->SetColorAndOpacity(FSlateColor(Color->CopyWithNewOpacity(Text->GetColorAndOpacity().GetSpecifiedColor().A)));
			}
		}
		else if (auto* Slider = Cast<USlider>(Target))
		{
			if (Fill) Slider->SetSliderBarColor(Fill->CopyWithNewOpacity(Slider->GetSliderBarColor().A));
			if (const FLinearColor* Indicator = FindColor(Theme, Binding.Indicator))
				Slider->SetSliderHandleColor(Indicator->CopyWithNewOpacity(Slider->GetSliderHandleColor().A));
		}
		else if (auto* Progress = Cast<UProgressBar>(Target))
		{
			if (Fill || Outline)
			{
				FProgressBarStyle Style = Progress->GetWidgetStyle();
				TintBrush(Style.BackgroundImage, Fill, Outline);
				Progress->SetWidgetStyle(Style);
			}
			if (const FLinearColor* Indicator = FindColor(Theme, Binding.Indicator))
				Progress->SetFillColorAndOpacity(Indicator->CopyWithNewOpacity(Progress->GetFillColorAndOpacity().A));
		}
		else if (auto* CheckBox = Cast<UCheckBox>(Target))
		{
			const FLinearColor* Indicator = FindColor(Theme, Binding.Indicator);
			const FLinearColor* Hovered = FindColor(Theme, Binding.HoveredFill);
			const FLinearColor* Pressed = FindColor(Theme, Binding.PressedFill);
			if (!Indicator && !Hovered && !Pressed) continue;
			FCheckBoxStyle Style = CheckBox->GetWidgetStyle();
			for (auto* Brush : {&Style.UncheckedImage, &Style.CheckedImage, &Style.UndeterminedImage})
				TintBrush(*Brush, Indicator, nullptr);
			for (auto* Brush : {&Style.UncheckedHoveredImage, &Style.CheckedHoveredImage, &Style.UndeterminedHoveredImage})
				TintBrush(*Brush, Hovered, nullptr);
			for (auto* Brush : {&Style.UncheckedPressedImage, &Style.CheckedPressedImage, &Style.UndeterminedPressedImage})
				TintBrush(*Brush, Pressed, nullptr);
			CheckBox->SetWidgetStyle(Style);
		}
		else if (Target->IsA<UButton>() || Target->IsA<UComboBoxString>())
		{
			const FLinearColor* Hovered = FindColor(Theme, Binding.HoveredFill);
			const FLinearColor* Pressed = FindColor(Theme, Binding.PressedFill);
			const FLinearColor* Indicator = FindColor(Theme, Binding.Indicator);
			if (!Fill && !Outline && !Hovered && !Pressed && !Indicator) continue;
			const auto TintButton = [&](FButtonStyle& Style)
			{
				TintBrush(Style.Normal, Fill, Outline);
				TintBrush(Style.Hovered, Hovered, Outline);
				TintBrush(Style.Pressed, Pressed, Outline);
			};
			if (auto* PlainButton = Cast<UButton>(Target))
			{
				FButtonStyle Style = PlainButton->GetStyle();
				TintButton(Style);
				PlainButton->SetStyle(Style);
			}
			else if (auto* Choice = Cast<UComboBoxString>(Target))
			{
				FComboBoxStyle Style = Choice->GetWidgetStyle();
				TintButton(Style.ComboButtonStyle.ButtonStyle);
				TintBrush(Style.ComboButtonStyle.MenuBorderBrush, Fill, Outline);
				TintBrush(Style.ComboButtonStyle.DownArrowImage, Indicator, nullptr);
				Choice->SetWidgetStyle(Style);
			}
		}
		else if (auto* Button = Cast<UPDButtonBase>(Target); Button && Binding.Button != EPDUIChromeButton::None)
		{
			Button->SetPresentationAppearance(Binding);
		}
	}
}
