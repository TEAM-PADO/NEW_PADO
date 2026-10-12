// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "PDStationPrepWidget.generated.h"

class UCommonTextBlock;
class UHorizontalBox;
class UPDButtonBase;
class UPDStationViewModel;
class UVerticalBox;

/**
 * 출격 준비 창(S03)이다. 준비 완료·취소와 방장의 게임 시작을 요청하고 거절 사유를 보여 준다.
 * 열려 있는 동안 이동·전투 입력을 막는다. Esc나 닫기로 닫는다.
 */
UCLASS()
class PADO_API UPDStationPrepWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDStationPrepWidget(const FObjectInitializer& ObjectInitializer);

protected:
	virtual bool IsSettlementView() const { return false; }
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;

	/** 버튼 위젯이다. 비어 있으면 공용 버튼(WBP_PDButton)을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Station")
	TSubclassOf<UPDButtonBase> ButtonClass;

private:
	friend class FPDStationSettlementTest;
	UPDButtonBase* AddButton(UHorizontalBox& Row, const FText& Label, bool bFirst);
	void Refresh();
	void HandleReadyClicked();
	void HandleExchangeClicked();
	void HandleStartClicked();
	void HandleCloseClicked();

	UPROPERTY(Transient)
	TObjectPtr<UPDStationViewModel> ViewModel;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> StatusText;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> MemberList;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> NoticeText;

	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> ReadyButton;

	/** 정거장 교환을 마쳤다고 확인한다. 방장이 정거장을 닫으려면 전원이 확인해야 한다. */
	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> ExchangeButton;

	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> StartButton;

	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> CloseButton;

	FDelegateHandle ViewChangedHandle;
};
