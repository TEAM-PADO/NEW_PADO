// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/SlateEnums.h"
#include "UI/PDActivatableWidget.h"
#include "PDQuantityDialogWidget.generated.h"

class UButton;
class UEditableTextBox;
class UTextBlock;

/**
 * 나누기·버리기 수량을 묻는 창이다. Modal 레이어에 올린다. 숫자만 받고 범위 밖이면 범위 끝으로 맞춘다.
 * Enter·확인은 수량을 넘기고 닫는다. Esc·취소는 아무것도 하지 않고 닫는다.
 *
 * WBP 없이 C++ 기본 모양으로 쓸 수 있다. WBP로 꾸미려면 이 클래스를 부모로 만들고 아래 이름을 맞춘 뒤
 * Project Settings → Game → PADO Inventory UI의 Quantity Dialog Class에 지정한다. 모두 선택이다.
 *   Text_Title, Text_Body (TextBlock), Input_Quantity (EditableTextBox),
 *   Button_Decrease, Button_Increase, Button_Max, Button_Confirm, Button_Cancel (Button)
 */
UCLASS(Blueprintable)
class PADO_API UPDQuantityDialogWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDQuantityDialogWidget(const FObjectInitializer& ObjectInitializer);

	/** 내용을 채운다. 레이어에 올린 직후 한 번 부른다. */
	void Setup(const FText& Title, const FText& Body, int32 InMinQuantity, int32 InMaxQuantity, int32 DefaultQuantity, TFunction<void(int32)> InOnConfirmed);

	/** 확인 없이 닫는다. 인벤토리 화면이 닫힐 때 쓴다. */
	void Cancel();

protected:
	virtual void NativeOnInitialized() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Title;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Body;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> Input_Quantity;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> Button_Decrease;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> Button_Increase;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> Button_Max;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> Button_Confirm;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> Button_Cancel;

private:
	/** WBP가 아니어서 트리가 비었으면 기본 모양을 만든다. */
	void BuildDefaultTree();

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
	int32 MinQuantity = 1;
	int32 MaxQuantity = 1;
	bool bIsClosing = false;
	bool bIsFilteringText = false;
};
