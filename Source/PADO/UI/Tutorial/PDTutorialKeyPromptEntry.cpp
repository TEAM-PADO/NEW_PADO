#include "UI/Tutorial/PDTutorialKeyPromptEntry.h"

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Common/PDUITheme.h"

namespace PDTutorialKeyPrompt
{
	constexpr float KeySize = 28.f;
}

TSharedRef<SWidget> UPDTutorialKeyPromptEntry::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget) BuildDefaultLayout();
	return Super::RebuildWidget();
}

void UPDTutorialKeyPromptEntry::BuildDefaultLayout()
{
	// 시안 값: 라벨 19, 키캡 28, 체크 15, 글자 흰색 + 그림자.
	const UPDUITheme& Theme = *UPDUITheme::Get();
	const auto MakeText = [this, &Theme](const FName Name, const int32 Size)
	{
		auto* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		FSlateFontInfo Font = Theme.BodyFont;
		Font.Size = Size;
		Text->SetFont(Font);
		Text->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		Text->SetShadowOffset(FVector2D(0.f, 1.f));
		Text->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.7f));
		return Text;
	};
	auto* Root = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;
	LabelText = MakeText(TEXT("LabelText"), 19);
	if (auto* LabelSlot = Root->AddChildToHorizontalBox(LabelText))
	{
		LabelSlot->SetVerticalAlignment(VAlign_Top);
		LabelSlot->SetPadding(FMargin(0.f, 3.f, 9.f, 0.f));
	}
	auto* Keys = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("KeyBox"));
	Root->AddChildToHorizontalBox(Keys);
	KeyBox = Keys;

	auto* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("KeyTemplate"));
	auto* Icon = WidgetTree->ConstructWidget<UPDInputKeyWidget>(UPDInputKeyWidget::StaticClass(), TEXT("KeyIcon"));
	Icon->IconHeight = PDTutorialKeyPrompt::KeySize;
	if (auto* IconSlot = Column->AddChildToVerticalBox(Icon)) IconSlot->SetHorizontalAlignment(HAlign_Center);
	auto* Check = MakeText(TEXT("KeyCheck"), 15);
	Check->SetText(FText::FromString(TEXT("✓")));
	Check->SetJustification(ETextJustify::Center);
	if (auto* CheckSlot = Column->AddChildToVerticalBox(Check)) CheckSlot->SetHorizontalAlignment(HAlign_Center);
	Root->AddChildToHorizontalBox(Column);
	KeyTemplate = Column;
}

void UPDTutorialKeyPromptEntry::SetPrompt(const TArray<FKey>& Keys, const FText& Label)
{
	for (UWidget* Column : KeyColumns)
	{
		if (Column) Column->RemoveFromParent();
	}
	KeyColumns.Reset();
	KeyViews.Reset();
	if (LabelText)
	{
		LabelText->SetText(Label);
		LabelText->SetVisibility(Label.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (KeyTemplate) KeyTemplate->SetVisibility(ESlateVisibility::Collapsed);
	if (!KeyBox || !KeyTemplate) return;

	for (int32 Index = 0; Index < Keys.Num(); ++Index)
	{
		UWidget* Column = PDUIAuthored::Clone(*this, KeyTemplate.Get());
		if (!Column) continue;
		auto* Icon = Cast<UPDInputKeyWidget>(PDUIAuthored::FindDescendant(*Column, TEXT("KeyIcon")));
		UWidget* Check = PDUIAuthored::FindDescendant(*Column, TEXT("KeyCheck"));
		if (Icon) Icon->SetKey(Keys[Index]);
		if (Check) Check->SetVisibility(ESlateVisibility::Hidden);
		Column->SetVisibility(ESlateVisibility::HitTestInvisible);
		UPanelSlot* AddedSlot = KeyBox->AddChild(Column);
		if (auto* KeySlot = Cast<UHorizontalBoxSlot>(AddedSlot))
		{
			// 키 왼쪽 끝 사이를 KeySpacing으로 맞춘다. 넓은 키(Shift 등)는 그만큼 밀린다.
			const float Width = Icon ? PDInputKey::Measure(Keys[Index], Icon->IconHeight).X : PDTutorialKeyPrompt::KeySize;
			const float Gap = Index + 1 < Keys.Num() ? FMath::Max(KeySpacing - Width, 6.f) : 0.f;
			KeySlot->SetPadding(FMargin(0.f, 0.f, Gap, 0.f));
		}
		KeyColumns.Add(Column);
		KeyViews.Add({ Icon, Check });
	}
}

void UPDTutorialKeyPromptEntry::SetKeyState(const int32 Index, const bool bHeld, const bool bChecked)
{
	if (!KeyViews.IsValidIndex(Index)) return;
	if (UPDInputKeyWidget* Icon = KeyViews[Index].Icon.Get())
	{
		Icon->SetRenderTranslation(FVector2D(0.f, bHeld ? PressedOffset : 0.f));
	}
	if (UWidget* Check = KeyViews[Index].Check.Get())
	{
		Check->SetVisibility(bChecked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
}
