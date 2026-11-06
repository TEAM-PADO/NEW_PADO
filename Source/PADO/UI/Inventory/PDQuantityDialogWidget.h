// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/SlateEnums.h"
#include "UI/PDActivatableWidget.h"
#include "PDQuantityDialogWidget.generated.h"

class UPDButtonBase;
class UEditableTextBox;
class UTextBlock;

/**
 * 나누기·버리기 수량을 묻는 창이다. Modal 레이어에 올린다. 숫자만 받고 범위 밖이면 범위 끝으로 맞춘다.
 * Enter·확인은 수량을 넘기고 닫는다. Esc·취소는 아무것도 하지 않고 닫는다.
 *
 * WBP_QuantityDialog에서 계층·스타일을 편집하고 Quantity Dialog Class로 연결한다.
 * 기존 공통 확인창 계층과 공용 버튼 WBP를 재사용한다.
 *   Text_Title, Text_Body (TextBlock), Input_Quantity (EditableTextBox),
 *   Button_Decrease, Button_Increase, Button_Max, Button_Confirm, Button_Cancel (PDButtonBase)
 */
UCLASS(Blueprintable)
class PADO_API UPDQuantityDialogWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDQuantityDialogWidget(const FObjectInitializer& ObjectInitializer);

	/** 내용을 채운다. 레이어에 올린 직후 한 번 부른다. */
	void Setup(const FText& Title, const FText& Body, int32 InMinQuantity, int32 InMaxQuantity, int32 DefaultQuantity,
		TFunction<void(int32)> InOnConfirmed, TFunction<void()> InOnCancelled = nullptr);

	/** 확인 없이 닫는다. 인벤토리 화면이 닫힐 때 쓴다. */
	void Cancel();
	/** Inventory sale presentation only; server pricing remains in the existing service request. */
	void SetSaleUnitPrice(int64 UnitPrice);

protected:
	virtual void NativeOnInitialized() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_Title;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_Body;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UEditableTextBox> Input_Quantity;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDButtonBase> Button_Decrease;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDButtonBase> Button_Increase;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDButtonBase> Button_Max;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDButtonBase> Button_Confirm;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDButtonBase> Button_Cancel;

private:
	void RefreshSalePrice();
	int64 SaleUnitPrice = 0;
	FText SaleItemName;
	/** 입력 칸의 숫자다. 비었거나 숫자가 아니면 INDEX_NONE이다. */
	int32 ReadQuantity() const;
	void WriteQuantity(int32 Quantity);

	UFUNCTION()
	void HandleTextChanged(const FText& Text);

	UFUNCTION()
	void HandleTextCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	UFUNCTION()
	void HandleDecreaseClicked();

	UFUNCTION()
	void HandleIncreaseClicked();

	UFUNCTION()
	void HandleMaxClicked();

	UFUNCTION()
	void HandleConfirmClicked();

	UFUNCTION()
	void HandleCancelClicked();

	void Close(bool bConfirmed);

	TFunction<void(int32)> OnConfirmed;
	TFunction<void()> OnCancelled;
	int32 MinQuantity = 1;
	int32 MaxQuantity = 1;
	bool bIsClosing = false;
	bool bIsFilteringText = false;
};
