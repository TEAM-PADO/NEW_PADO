// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/Station/Enum/PDStationExitVoteResponse.h"
#include "Core/Station/Enum/PDStationExitVoteState.h"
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
	 * WBP_StationHUD가 정거장 틀을 소유하고 기존 공통 RaidHUD를 합성한다.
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
	friend class FPDDesignDViewsTest;
	void Refresh();
	/** 새 종료 투표가 시작되면 투표 창(S20)을 한 번 연다. 닫아도 같은 투표에는 다시 열지 않는다. */
	void OpenExitVoteOnce();
	void RefreshVoteAudio();
	void RefreshBanner();
	void ExpireHostReadyBanner();
	FGuid PromptedExitVoteId;
	FGuid LastSoundVoteId;
	EPDStationExitVoteState LastSoundVoteState = EPDStationExitVoteState::Idle;
	EPDStationExitVoteResponse LastSoundVoteResponse = EPDStationExitVoteResponse::Pending;
	TWeakObjectPtr<class UAudioComponent> VoteAudio;
	bool bFeedbackInitialized = false;
	bool bDepartureAudioPlayed = false;
	bool bWasHostUnready = false;
	float CountdownRemaining = 0.f;
	FTimerHandle HostReadyBannerTimer;

	UPROPERTY(Transient)
	TObjectPtr<UPDStationViewModel> ViewModel;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UCommonTextBlock> StatusText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> ReadyHintText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> NoticeText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> RegionNameText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UImage> RegionImage;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class USizeBox> RegionImageSize;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> MemberTemplate;
	/** HUD만 열어도 시청 기본 썸네일을 패키징에 포함한다. */
	UPROPERTY() TObjectPtr<class UTexture2D> RegionAtlas;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UVerticalBox> MemberList;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UBorder> Banner;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UCommonTextBlock> BannerText;

	FDelegateHandle ViewChangedHandle;
};
