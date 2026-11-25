// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDQuantityDialogWidget.h"

#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDQuantityRules.h"
#include "UI/Inventory/PDInventoryUIUtils.h"

UPDQuantityDialogWidget::UPDQuantityDialogWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsBackHandler = true;

	// 떠 있는 동안 뒤의 인벤토리 화면이 입력을 받지 않게 한다.
	bIsModal = true;
	SetIsFocusable(true);
}

void UPDQuantityDialogWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (Input_Quantity)
	{
		Input_Quantity->SetSelectAllTextWhenFocused(true);
		Input_Quantity->OnTextChanged.AddDynamic(this, &ThisClass::HandleTextChanged);
		Input_Quantity->OnTextCommitted.AddDynamic(this, &ThisClass::HandleTextCommitted);
	}
	if (Button_Decrease)
	{
		Button_Decrease->OnClicked().AddUObject(this, &ThisClass::HandleDecreaseClicked);
	}
	if (Button_Increase)
	{
		Button_Increase->OnClicked().AddUObject(this, &ThisClass::HandleIncreaseClicked);
	}
	if (Button_Max)
	{
		Button_Max->OnClicked().AddUObject(this, &ThisClass::HandleMaxClicked);
	}
	if (Button_Confirm)
	{
		Button_Confirm->OnClicked().AddUObject(this, &ThisClass::HandleConfirmClicked);
	}
	if (Button_Cancel)
	{
		Button_Cancel->OnClicked().AddUObject(this, &ThisClass::HandleCancelClicked);
	}
}


void UPDQuantityDialogWidget::Setup(
	const FText& Title,
	const FText& Body,
	const int32 InMinQuantity,
	const int32 InMaxQuantity,
	const int32 DefaultQuantity,
	TFunction<void(int32)> InOnConfirmed,
	TFunction<void()> InOnCancelled)
{
	MinQuantity = FMath::Max(InMinQuantity, 1);
	MaxQuantity = InMaxQuantity;
	OnConfirmed = MoveTemp(InOnConfirmed);
	OnCancelled = MoveTemp(InOnCancelled);
	bIsClosing = false;
	SaleUnitPrice = 0;
	SaleItemName = Body;
	if (Button_Confirm)
	{
		Button_Confirm->SetButtonText(NSLOCTEXT("PADO.Inventory", "QuantityConfirm", "확인"));
		Button_Confirm->SetIsEnabled(true);
	}

	if (Text_Title)
	{
		Text_Title->SetText(Title);
	}
	if (Text_Body)
	{
		Text_Body->SetText(FPDQuantityRange(MaxQuantity, MinQuantity).HasChoice()
			? FText::Format(PDInventoryUI::GetText(TEXT("Dialog.Range")), Body, FText::AsNumber(MinQuantity), FText::AsNumber(MaxQuantity)) : Body);
	}
	WriteQuantity(DefaultQuantity);
	RequestRefreshFocus();
}

void UPDQuantityDialogWidget::RefreshControls()
{
	const FPDQuantityRange Range(MaxQuantity, MinQuantity);
	const auto QuantityVisibility = Range.HasChoice() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
	if (auto* Controls = GetWidgetFromName(TEXT("HorizontalBox_Input"))) Controls->SetVisibility(QuantityVisibility);
	Input_Quantity->SetVisibility(QuantityVisibility);
	Button_Decrease->SetVisibility(QuantityVisibility);
	Button_Increase->SetVisibility(QuantityVisibility);
	Button_Max->SetVisibility(QuantityVisibility);
	const int32 Value = ReadQuantity();
	if (Button_Confirm) Button_Confirm->SetIsEnabled(Value != INDEX_NONE && !bIsClosing);
	if (Button_Decrease) Button_Decrease->SetIsEnabled(Range.IsAvailable() && Value > MinQuantity && !bIsClosing);
	if (Button_Increase) Button_Increase->SetIsEnabled(Range.IsAvailable() && (Value == INDEX_NONE || Value < MaxQuantity) && !bIsClosing);
	if (Button_Max) Button_Max->SetIsEnabled(Range.IsAvailable() && Value != MaxQuantity && !bIsClosing);
	RefreshSalePrice();
}

void UPDQuantityDialogWidget::SetSaleUnitPrice(const int64 UnitPrice)
{
	SaleUnitPrice = FMath::Max<int64>(UnitPrice, 0);
	RefreshControls();
}

void UPDQuantityDialogWidget::RefreshSalePrice()
{
	if (SaleUnitPrice <= 0) return;
	const int32 Quantity = ReadQuantity();
	const FText Total = Quantity == INDEX_NONE ? FText::FromString(TEXT("—")) : FText::AsNumber(SaleUnitPrice * Quantity);
	if (Text_Body) Text_Body->SetText(FText::Format(NSLOCTEXT("PADO.Inventory", "SalePriceSummary", "{0}\n개당 ◇ {1} · 보유 {2}개\n판매 금액  ◇ {3}"),
		SaleItemName, FText::AsNumber(SaleUnitPrice), FText::AsNumber(MaxQuantity), Total));
	if (Button_Confirm)
	{
		Button_Confirm->SetButtonText(FText::Format(NSLOCTEXT("PADO.Inventory", "SaleConfirm", "판매  +◇ {0}"), Total));
		Button_Confirm->SetIsEnabled(Quantity != INDEX_NONE && !bIsClosing);
	}
}

void UPDQuantityDialogWidget::Cancel()
{
	Close(false);
}

bool UPDQuantityDialogWidget::HandleScreenBackAction()
{
	Close(false);
	return true;
}

UWidget* UPDQuantityDialogWidget::NativeGetDesiredFocusTarget() const
{
	return FPDQuantityRange(MaxQuantity, MinQuantity).HasChoice() ? static_cast<UWidget*>(Input_Quantity) : static_cast<UWidget*>(Button_Confirm);
}

int32 UPDQuantityDialogWidget::ReadQuantity() const
{
	if (!Input_Quantity)
	{
		return INDEX_NONE;
	}

	const int32 Value = FPDQuantityRange(MaxQuantity, MinQuantity).Read(Input_Quantity->GetText().ToString()).Get(INDEX_NONE);
	return Value != INDEX_NONE && SaleUnitPrice > 0 && SaleUnitPrice > MAX_int64 / Value ? INDEX_NONE : Value;
}

void UPDQuantityDialogWidget::WriteQuantity(const int32 Quantity)
{
	if (Input_Quantity)
	{
		const int32 Value = FPDQuantityRange(MaxQuantity, MinQuantity).Clamp(Quantity);
		Input_Quantity->SetText(Value == INDEX_NONE ? FText::GetEmpty() : FText::AsNumber(Value, &FNumberFormattingOptions::DefaultNoGrouping()));
	}
	RefreshControls();
}

void UPDQuantityDialogWidget::HandleTextChanged(const FText& Text)
{
	if (bIsFilteringText)
	{
		return;
	}

	// 숫자만 남긴다. 범위는 입력 중이 아니라 확인할 때 맞춘다(1을 지우고 15를 쓸 수 있게).
	const FString Digits = FPDQuantityRange::Digits(Text.ToString());

	if (Digits != Text.ToString())
	{
		TGuardValue<bool> Guard(bIsFilteringText, true);
		Input_Quantity->SetText(FText::FromString(Digits));
	}
	RefreshControls();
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
	WriteQuantity(Quantity == INDEX_NONE ? MinQuantity : FPDQuantityRange(MaxQuantity, MinQuantity).Step(Quantity, -1));
}

void UPDQuantityDialogWidget::HandleIncreaseClicked()
{
	const int32 Quantity = ReadQuantity();
	WriteQuantity(Quantity == INDEX_NONE ? MinQuantity : FPDQuantityRange(MaxQuantity, MinQuantity).Step(Quantity, 1));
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
	TFunction<void()> CancelCallback = MoveTemp(OnCancelled);
	OnConfirmed = nullptr;
	OnCancelled = nullptr;

	// 창을 먼저 내린 뒤 결과를 알린다.
	DeactivateWidget();
	if (bConfirmed && Callback)
	{
		Callback(Quantity);
	}
	else if (!bConfirmed && CancelCallback)
	{
		CancelCallback();
	}
}

