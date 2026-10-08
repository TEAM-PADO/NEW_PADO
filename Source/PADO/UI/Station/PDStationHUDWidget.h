// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "PDStationHUDWidget.generated.h"

class UBorder;
class UCommonTextBlock;
class UPDStationViewModel;
class UVerticalBox;

/**
 * 정거장 HUD(S03)다. 파티 목록과 준비 상태, 출격 진행(S04 정거장 쪽)을 항상 보여 준다.
 * 게임 입력을 막지 않는다. 출격 준비 창은 [P]로 연다.
 * WBP에서 배치를 바꾸지 않으면 C++에서 기본 배치를 만든다.
 */
UCLASS()
class PADO_API UPDStationHUDWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDStationHUDWidget(const FObjectInitializer& ObjectInitializer);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void Refresh();

	UPROPERTY(Transient)
	TObjectPtr<UPDStationViewModel> ViewModel;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> StatusText;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> MemberList;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> Banner;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> BannerText;

	FDelegateHandle ViewChangedHandle;
};
