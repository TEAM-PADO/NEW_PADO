#include "UI/Testing/PDOTYInteractionPrompt.h"
#include "UI/Common/PDUITheme.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"

UPDOTYInteractionPrompt::UPDOTYInteractionPrompt(const FObjectInitializer& Initializer) : Super(Initializer)
{
 // Theme colors/family are applied manually below, using the normal screen-space font size.
 bApplyUITheme = false;
}

TSharedRef<SWidget> UPDOTYInteractionPrompt::RebuildWidget()
{
 if (!WidgetTree->RootWidget)
 {
  const auto* Theme = UPDUITheme::Resolve(this);
  auto* Panel = WidgetTree->ConstructWidget<UBorder>();
  WidgetTree->RootWidget = Panel;
  Panel->SetBrushColor(Theme->Panel);
  // Render text directly at the theme size in screen space.
  Panel->SetPadding(FMargin(8, 6));
  auto* Body = WidgetTree->ConstructWidget<UVerticalBox>();
  Panel->AddChild(Body);
  NameText = WidgetTree->ConstructWidget<UCommonTextBlock>();
  NameText->SetJustification(ETextJustify::Center);
  Body->AddChildToVerticalBox(NameText)->SetPadding(FMargin(2, 0, 2, 0));
  PromptRow = WidgetTree->ConstructWidget<UHorizontalBox>();
  Body->AddChildToVerticalBox(PromptRow)->SetHorizontalAlignment(HAlign_Center);
  auto* KeyBox = WidgetTree->ConstructWidget<UBorder>();
  KeyBox->SetBrushColor(Theme->Accent);
  KeyBox->SetPadding(FMargin(8, 4));
  PromptRow->AddChildToHorizontalBox(KeyBox);
  auto* KeyText = WidgetTree->ConstructWidget<UCommonTextBlock>();
  KeyText->SetText(UPDQuestViewModel::Text(TEXT("Prompt.Key")));
  KeyBox->AddChild(KeyText);
  ActionText = WidgetTree->ConstructWidget<UCommonTextBlock>();
  auto* ActionSlot = PromptRow->AddChildToHorizontalBox(ActionText);
  ActionSlot->SetPadding(FMargin(10, 0, 4, 0));
  ActionSlot->SetVerticalAlignment(VAlign_Center);
  for (auto* Text : {KeyText, ActionText.Get(), NameText.Get()})
  {
   auto Font = Theme->BodyFont.FontObject ? Theme->BodyFont : Text->GetFont();
   Font.Size = Theme->BodyFontSize;
   Text->SetFont(Font);
   Text->SetColorAndOpacity(Theme->Foreground);
  }
  PromptRow->SetVisibility(ESlateVisibility::Collapsed);
  SetVisibility(ESlateVisibility::HitTestInvisible);
 }
 return Super::RebuildWidget();
}
void UPDOTYInteractionPrompt::SetPrompt(const FText& Action, bool bShow)
{
 if (ActionText) ActionText->SetText(Action);
 if (PromptRow) PromptRow->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}
void UPDOTYInteractionPrompt::SetName(const FText& Name)
{
 if (NameText)
 {
  NameText->SetText(Name);
  NameText->SetVisibility(Name.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
 }
}
bool UPDOTYInteractionPrompt::IsPromptVisible() const { return PromptRow && PromptRow->GetVisibility() != ESlateVisibility::Collapsed; }
