// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDQuantityDialogWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "PDInventoryUI"

UPDQuantityDialogWidget::UPDQuantityDialogWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsBackHandler = true;

	// 떠 있는 동안 뒤의 인벤토리 화면이 입력을 받지 않게 한다.
	bIsModal = true;
}

void UPDQuantityDialogWidget::NativeOnInitialized()
{
	if (!WidgetTree->RootWidget)
	{
		BuildDefaultTree();
	}

	Super::NativeOnInitialized();

	if (Input_Quantity)
	{
		Input_Quantity->SetSelectAllTextWhenFocused(true);
		Input_Quantity->OnTextChanged.AddDynamic(this, &ThisClass::HandleTextChanged);
		Input_Quantity->OnTextCommitted.AddDynamic(this, &ThisClass::HandleTextCommitted);
	}
	if (Button_Decrease)
	{
		Button_Decrease->OnClicked.AddDynamic(this, &ThisClass::HandleDecreaseClicked);
	}
	if (Button_Increase)
	{
		Button_Increase->OnClicked.AddDynamic(this, &ThisClass::HandleIncreaseClicked);
	}
	if (Button_Max)
	{
		Button_Max->OnClicked.AddDynamic(this, &ThisClass::HandleMaxClicked);
	}
	if (Button_Confirm)
	{
		Button_Confirm->OnClicked.AddDynamic(this, &ThisClass::HandleConfirmClicked);
	}
	if (Button_Cancel)
	{
		Button_Cancel->OnClicked.AddDynamic(this, &ThisClass::HandleCancelClicked);
	}
}

void UPDQuantityDialogWidget::BuildDefaultTree()
{
	const FSlateFontInfo TitleFont = FCoreStyle::GetDefaultFontStyle("Bold", 18);
	const FSlateFontInfo BodyFont = FCoreStyle::GetDefaultFontStyle("Regular", 13);

	auto MakeText = [this](const TCHAR* Name, const FSlateFontInfo& Font, const FLinearColor& Color)
	{
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		Text->SetFont(Font);
		Text->SetColorAndOpacity(FSlateColor(Color));
		return Text;
	};

	auto MakeButton = [this, &BodyFont, &MakeText](const TCHAR* Name, const FText& Label)
	{
		UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		Button->SetBackgroundColor(FLinearColor(0.12f, 0.2f, 0.3f, 1.0f));
		UTextBlock* Text = MakeText(*FString::Printf(TEXT("%s_Label"), Name), BodyFont, FLinearColor::White);
		Text->SetText(Label);
		if (UButtonSlot* LabelSlot = Cast<UButtonSlot>(Button->AddChild(Text)))
		{
			LabelSlot->SetPadding(FMargin(12.0f, 4.0f));
		}
		return Button;
	};

	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Overlay_Root"));
	WidgetTree->RootWidget = Root;

	// 뒤 화면을 덮어 바깥 클릭이 인벤토리에 닿지 않게 한다.
	UBorder* Dim = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_Dim"));
	Dim->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
	UOverlaySlot* DimSlot = Root->AddChildToOverlay(Dim);
	DimSlot->SetHorizontalAlignment(HAlign_Fill);
	DimSlot->SetVerticalAlignment(VAlign_Fill);

	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_Panel"));
	Panel->SetBrushColor(FLinearColor(0.04f, 0.05f, 0.07f, 0.97f));
	Panel->SetPadding(FMargin(20.0f));
	UOverlaySlot* PanelSlot = Root->AddChildToOverlay(Panel);
	PanelSlot->SetHorizontalAlignment(HAlign_Center);
	PanelSlot->SetVerticalAlignment(VAlign_Center);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("VerticalBox_Content"));
	Panel->SetContent(Column);

	Text_Title = MakeText(TEXT("Text_Title"), TitleFont, FLinearColor::White);
	Column->AddChildToVerticalBox(Text_Title);

	Text_Body = MakeText(TEXT("Text_Body"), BodyFont, FLinearColor(0.75f, 0.78f, 0.82f, 1.0f));
	Column->AddChildToVerticalBox(Text_Body)->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 0.0f));

	UHorizontalBox* InputRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HorizontalBox_Input"));
	Column->AddChildToVerticalBox(InputRow)->SetPadding(FMargin(0.0f, 14.0f, 0.0f, 0.0f));

	Button_Decrease = MakeButton(TEXT("Button_Decrease"), LOCTEXT("QuantityDecrease", "-"));
	InputRow->AddChildToHorizontalBox(Button_Decrease)->SetVerticalAlignment(VAlign_Center);

	USizeBox* InputBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SizeBox_Input"));
	InputBox->SetWidthOverride(120.0f);
	Input_Quantity = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("Input_Quantity"));
	Input_Quantity->SetJustification(ETextJustify::Center);
	Input_Quantity->SetForegroundColor(FLinearColor(0.03f, 0.03f, 0.04f, 1.0f));
	FEditableTextBoxStyle InputStyle = Input_Quantity->GetWidgetStyle();
	InputStyle.SetFont(BodyFont);
	Input_Quantity->SetWidgetStyle(InputStyle);
	InputBox->SetContent(Input_Quantity);
	UHorizontalBoxSlot* InputSlot = InputRow->AddChildToHorizontalBox(InputBox);
	InputSlot->SetPadding(FMargin(6.0f, 0.0f));
	InputSlot->SetVerticalAlignment(VAlign_Center);

	Button_Increase = MakeButton(TEXT("Button_Increase"), LOCTEXT("QuantityIncrease", "+"));
	InputRow->AddChildToHorizontalBox(Button_Increase)->SetVerticalAlignment(VAlign_Center);

	Button_Max = MakeButton(TEXT("Button_Max"), LOCTEXT("QuantityMax", "최대"));
	UHorizontalBoxSlot* MaxSlot = InputRow->AddChildToHorizontalBox(Button_Max);
	MaxSlot->SetPadding(FMargin(6.0f, 0.0f, 0.0f, 0.0f));
	MaxSlot->SetVerticalAlignment(VAlign_Center);

	UHorizontalBox* ButtonRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HorizontalBox_Buttons"));
	UVerticalBoxSlot* ButtonRowSlot = Column->AddChildToVerticalBox(ButtonRow);
	ButtonRowSlot->SetPadding(FMargin(0.0f, 16.0f, 0.0f, 0.0f));
	ButtonRowSlot->SetHorizontalAlignment(HAlign_Right);

	Button_Confirm = MakeButton(TEXT("Button_Confirm"), LOCTEXT("QuantityConfirm", "확인"));
	ButtonRow->AddChildToHorizontalBox(Button_Confirm);

	Button_Cancel = MakeButton(TEXT("Button_Cancel"), LOCTEXT("QuantityCancel", "취소"));
	ButtonRow->AddChildToHorizontalBox(Button_Cancel)->SetPadding(FMargin(8.0f, 0.0f, 0.0f, 0.0f));
}

void UPDQuantityDialogWidget::Setup(
	const FText& Title,
	const FText& Body,
	const int32 InMinQuantity,
	const int32 InMaxQuantity,
	const int32 DefaultQuantity,
	TFunction<void(int32)> InOnConfirmed)
{
	MinQuantity = FMath::Max(InMinQuantity, 1);
	MaxQuantity = FMath::Max(InMaxQuantity, MinQuantity);
	OnConfirmed = MoveTemp(InOnConfirmed);
	bIsClosing = false;

	if (Text_Title)
	{
		Text_Title->SetText(Title);
	}
	if (Text_Body)
	{
		Text_Body->SetText(FText::Format(LOCTEXT("QuantityRange", "{0}\n{1} ~ {2}개"), Body, FText::AsNumber(MinQuantity), FText::AsNumber(MaxQuantity)));
	}
	WriteQuantity(DefaultQuantity);
}

void UPDQuantityDialogWidget::Cancel()
{
	Close(false);
}

bool UPDQuantityDialogWidget::NativeOnHandleBackAction()
{
	Close(false);
	return true;
}

UWidget* UPDQuantityDialogWidget::NativeGetDesiredFocusTarget() const
{
	return Input_Quantity;
}

int32 UPDQuantityDialogWidget::ReadQuantity() const
{
	if (!Input_Quantity)
	{
		return MinQuantity;
	}

	int64 Parsed = 0;
	const FString Text = Input_Quantity->GetText().ToString();
	if (Text.IsEmpty() || !LexTryParseString(Parsed, *Text))
	{
		return INDEX_NONE;
	}
	return static_cast<int32>(FMath::Clamp<int64>(Parsed, MinQuantity, MaxQuantity));
}

void UPDQuantityDialogWidget::WriteQuantity(const int32 Quantity)
{
	if (Input_Quantity)
	{
		Input_Quantity->SetText(FText::AsNumber(FMath::Clamp(Quantity, MinQuantity, MaxQuantity), &FNumberFormattingOptions::DefaultNoGrouping()));
	}
}

void UPDQuantityDialogWidget::HandleTextChanged(const FText& Text)
{
	if (bIsFilteringText)
	{
		return;
	}

	// 숫자만 남긴다. 범위는 입력 중이 아니라 확인할 때 맞춘다(1을 지우고 15를 쓸 수 있게).
	FString Digits;
	for (const TCHAR Character : Text.ToString())
	{
		if (FChar::IsDigit(Character))
		{
			Digits.AppendChar(Character);
		}
	}
	Digits.LeftInline(9);

	if (Digits != Text.ToString())
	{
		TGuardValue<bool> Guard(bIsFilteringText, true);
		Input_Quantity->SetText(FText::FromString(Digits));
	}
}

void UPDQuantityDialogWidget::HandleTextCommitted(const FText& Text, const ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter)
	{
		Close(true);
	}
}

void UPDQuantityDialogWidget::HandleDecreaseClicked()
{
	const int32 Quantity = ReadQuantity();
	WriteQuantity(Quantity == INDEX_NONE ? MinQuantity : Quantity - 1);
}

void UPDQuantityDialogWidget::HandleIncreaseClicked()
{
	const int32 Quantity = ReadQuantity();
	WriteQuantity(Quantity == INDEX_NONE ? MinQuantity : Quantity + 1);
}

void UPDQuantityDialogWidget::HandleMaxClicked()
{
	WriteQuantity(MaxQuantity);
}

void UPDQuantityDialogWidget::HandleConfirmClicked()
{
	Close(true);
}

void UPDQuantityDialogWidget::HandleCancelClicked()
{
	Close(false);
}

void UPDQuantityDialogWidget::Close(const bool bConfirmed)
{
	if (bIsClosing)
	{
		return;
	}

	const int32 Quantity = bConfirmed ? ReadQuantity() : INDEX_NONE;
	if (bConfirmed && Quantity == INDEX_NONE)
	{
		// 비어 있으면 확인하지 않고 그대로 둔다.
		return;
	}

	bIsClosing = true;
	TFunction<void(int32)> Callback = MoveTemp(OnConfirmed);
	OnConfirmed = nullptr;

	// 창을 먼저 내린 뒤 결과를 알린다.
	DeactivateWidget();
	if (bConfirmed && Callback)
	{
		Callback(Quantity);
	}
}

#undef LOCTEXT_NAMESPACE
