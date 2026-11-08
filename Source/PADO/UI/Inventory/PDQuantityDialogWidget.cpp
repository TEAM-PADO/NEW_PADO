// Copyright PADO. All Rights Reserved.

#include "UI/Inventory/PDQuantityDialogWidget.h"

#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "UI/Common/PDButtonBase.h"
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
	MaxQuantity = FMath::Max(InMaxQuantity, MinQuantity);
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
		Text_Body->SetText(FText::Format(PDInventoryUI::GetText(TEXT("Dialog.Range")), Body, FText::AsNumber(MinQuantity), FText::AsNumber(MaxQuantity)));
	}
	WriteQuantity(DefaultQuantity);
}

void UPDQuantityDialogWidget::SetSaleUnitPrice(const int64 UnitPrice)
{
	SaleUnitPrice = FMath::Max<int64>(UnitPrice, 0);
	RefreshSalePrice();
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
		Button_Confirm->SetIsEnabled(Quantity != INDEX_NONE);
	}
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

FReply UPDQuantityDialogWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	// Editable text consumes Escape to revert edits unless the owning modal handles it first.
	if (Event.GetKey() == EKeys::Escape)
	{
		if (!Event.IsRepeat()) Close(false);
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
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
	RefreshSalePrice();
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
	RefreshSalePrice();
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

