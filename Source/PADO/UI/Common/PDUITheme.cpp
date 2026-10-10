#include "UI/Common/PDUITheme.h"
#include "UI/PDUISettings.h"
#include "UI/PDActivatableWidget.h"
#include "UI/Common/PDUserWidget.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/Slider.h"

namespace
{
	bool IsMutedText(const FString& Name)
	{
		return Name.Contains(TEXT("Hint")) || Name.StartsWith(TEXT("Text_Sub")) ||
			Name.StartsWith(TEXT("Text_Desc")) || Name.StartsWith(TEXT("Text_Muted"));
	}

	/** 테마에 글꼴이 지정된 경우에만 글꼴 종류를 바꾼다. 크기는 호출하는 쪽에서 정한다. */
	void ApplyFontFamily(FSlateFontInfo& Font, const FSlateFontInfo& Source)
	{
		if (Source.FontObject)
		{
			Font.FontObject = Source.FontObject;
			Font.TypefaceFontName = Source.TypefaceFontName;
			Font.LetterSpacing = Source.LetterSpacing;
		}
	}

	/** 그림이 지정돼 있으면 그대로 쓰고, 없으면 단색 상자로 칠한다. */
	FSlateBrush MakeBackground(const FSlateBrush& Image, const FLinearColor& Color)
	{
		if (Image.GetResourceObject())
		{
			return Image;
		}
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::Box;
		Brush.TintColor = Color;
		return Brush;
	}
}

const UPDUITheme* UPDUITheme::Get()
{
	const auto Theme = GetDefault<UPDUISettings>()->Theme.LoadSynchronous();
	return Theme ? Theme : GetDefault<UPDUITheme>();
}

const UPDUITheme* UPDUITheme::Resolve(const UWidget* Widget)
{
	// 디자이너에서 만든 위젯의 Outer는 WidgetTree → 그 트리를 가진 위젯 순서라 바깥 화면까지 따라 올라갈 수 있다.
	for (const UObject* Object = Widget; Object; Object = Object->GetOuter())
	{
		TSoftObjectPtr<UPDUITheme> Override;
		if (const auto* Screen = Cast<UPDActivatableWidget>(Object))
		{
			Override = Screen->GetThemeOverride();
		}
		else if (const auto* Part = Cast<UPDUserWidget>(Object))
		{
			Override = Part->GetThemeOverride();
		}
		if (!Override.IsNull())
		{
			if (const UPDUITheme* Theme = Override.LoadSynchronous())
			{
				return Theme;
			}
		}
	}
	return Get();
}

void UPDUITheme::Apply(UUserWidget* Widget)
{
	Apply(Widget, Resolve(Widget));
}

void UPDUITheme::Apply(UUserWidget* Widget, const UPDUITheme* Theme)
{
	if (!Widget || !Widget->WidgetTree || !Theme) return;
	Widget->WidgetTree->ForEachWidget([Theme](UWidget* Child)
	{
		const FString Name = Child->GetName();
		if (auto* Text = Cast<UTextBlock>(Child))
		{
			const bool bTitle = Name == TEXT("Text_Title");
			auto Font = Text->GetFont();
			ApplyFontFamily(Font, Theme->BodyFont);
			if (bTitle) ApplyFontFamily(Font, Theme->TitleFont);
			Font.Size = bTitle ? Theme->TitleFontSize : Theme->BodyFontSize;
			Text->SetFont(Font);
			Text->SetColorAndOpacity(IsMutedText(Name) ? Theme->Muted : Theme->Foreground);
		}
		if (auto* Border = Cast<UBorder>(Child))
		{
			if (Name == TEXT("Border_Window") || Name == TEXT("Border_Dialog"))
			{
				Border->SetBrush(MakeBackground(Theme->PanelImage, Theme->Panel));
				if (Name == TEXT("Border_Window")) Border->SetPadding(Theme->PanelPadding);
			}
			else if (Name == TEXT("Border_Row"))
			{
				Border->SetBrush(MakeBackground(Theme->RowImage, Theme->Surface));
			}
		}
		if (auto* Image = Cast<UImage>(Child))
			if (Name == TEXT("Image_Dim")) Image->SetColorAndOpacity(Theme->Dim);
		if (auto* Size = Cast<USizeBox>(Child))
		{
			if (Name == TEXT("SizeBox_Row")) Size->SetHeightOverride(Theme->RowHeight);
			if (Name == TEXT("SizeBox_Window"))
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
