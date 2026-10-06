#include "UI/Common/PDUITheme.h"
#include "UI/PDUISettings.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/Slider.h"

const UPDUITheme* UPDUITheme::Get()
{
	const auto Theme = GetDefault<UPDUISettings>()->Theme.LoadSynchronous();
	return Theme ? Theme : GetDefault<UPDUITheme>();
}

void UPDUITheme::Apply(UUserWidget* Widget)
{
	if (!Widget || !Widget->WidgetTree) return;
	const auto* Theme = Get();
	Widget->WidgetTree->ForEachWidget([Theme](UWidget* Child)
	{
		if (auto* Text = Cast<UTextBlock>(Child))
		{
			auto Font = Text->GetFont();
			const bool bTitle = Child->GetFName() == TEXT("Text_Title");
			Font.Size = bTitle ? Theme->TitleFontSize : Theme->BodyFontSize;
			Text->SetFont(Font);
			Text->SetColorAndOpacity(Theme->Foreground);
		}
		if (auto* Border = Cast<UBorder>(Child))
		{
			const bool bWindow = Child->GetFName() == TEXT("Border_Window");
			if (bWindow || Child->GetFName() == TEXT("Border_Row"))
			{
				FSlateBrush Brush;
				Brush.DrawAs = ESlateBrushDrawType::Box;
				Brush.TintColor = bWindow ? Theme->Panel : Theme->Surface;
				Border->SetBrush(Brush);
				if (bWindow) Border->SetPadding(Theme->PanelPadding);
			}
		}
		if (auto* Image = Cast<UImage>(Child))
			if (Child->GetFName() == TEXT("Image_Dim")) Image->SetColorAndOpacity(Theme->Dim);
		if (auto* Size = Cast<USizeBox>(Child))
		{
			if (Child->GetFName() == TEXT("SizeBox_Row")) Size->SetHeightOverride(Theme->RowHeight);
			if (Child->GetFName() == TEXT("SizeBox_Window"))
			{
				Size->SetWidthOverride(Theme->SettingsSize.X);
				Size->SetHeightOverride(Theme->SettingsSize.Y);
			}
		}
		if (auto* Slider = Cast<USlider>(Child))
		{
			Slider->SetSliderBarColor(Theme->Line);
			Slider->SetSliderHandleColor(Theme->Accent);
		}
	});
}
