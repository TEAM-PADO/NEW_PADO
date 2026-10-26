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
 * 정거장 HUD(S03)다. 오른쪽 선택된 레이드 패널에 맵·팀원 준비·입력 안내를 모아 표시한다.
 * 출격 진행(S04 정거장 쪽)은 중앙 배너로도 보여 준다.
 * 게임 입력을 막지 않는다. 참가자는 [P]로 준비/취소, 방장은 문에서 출격을 요청한다.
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
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	friend class FPDStationRegionUITest;
	void Refresh();
	/** 새 종료 투표가 시작되면 투표 창(S20)을 한 번 연다. 닫아도 같은 투표에는 다시 열지 않는다. */
	void OpenExitVoteOnce();
	FGuid PromptedExitVoteId;
	float CountdownRemaining = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UPDStationViewModel> ViewModel;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> StatusText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> ReadyHintText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> NoticeText;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> RegionNameText;
	UPROPERTY(Transient) TObjectPtr<class UImage> RegionImage;
	UPROPERTY(Transient) TObjectPtr<class USizeBox> RegionImageSize;
	/** HUD만 열어도 시청 기본 썸네일을 패키징에 포함한다. */
	UPROPERTY() TObjectPtr<class UTexture2D> RegionAtlas;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> MemberList;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> Banner;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> BannerText;

	FDelegateHandle ViewChangedHandle;
};
