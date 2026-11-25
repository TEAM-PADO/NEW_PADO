// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDUserWidget.h"
#include "UI/Save/Enum/PDSaveStatus.h"
#include "PDSaveStatusWidget.generated.h"

class UBorder;
class UWidgetSwitcher;
class UPDSaveStatusViewModel;

/** 게임 화면 오른쪽 위의 개인 저장 상태 표시다. 입력을 받지 않고 레이어 위에 항상 떠 있다. */
UCLASS()
class PADO_API UPDSaveStatusWidget : public UPDUserWidget
{
	GENERATED_BODY()

public:
	/** 레이드·메인 메뉴처럼 Esc 재저장 버튼이 없는 화면은 기존 실패 문구만 표시합니다. */
	static FText GetStatusText(EPDSaveStatus Status, bool bHideRetryHint);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	friend class FPDDesignDViewsTest;
	/** Chooses authored icon states only; size, brushes, tint and motion live in the WBP. */
	void ApplyStatus(EPDSaveStatus Status, bool bHideRetryHint);
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UBorder> Panel;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UWidgetSwitcher> StatusIcons;

	TWeakObjectPtr<UPDSaveStatusViewModel> ViewModel;
	EPDSaveStatus ShownStatus = EPDSaveStatus::Hidden;
	bool bShownRetryHintHidden = false;
	bool bRefreshStatus = true;
};
