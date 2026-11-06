// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "UI/Station/PDStationSelectionTypes.h"
#include "PDStationPrepWidget.generated.h"

class UCommonTextBlock;
class UHorizontalBox;
class UPDButtonBase;
class UPDStationViewModel;
class UVerticalBox;

/**
 * 출격 준비 창(S03)이다. 준비 완료·취소와 방장의 게임 시작을 요청하고 거절 사유를 보여 준다.
 * 방장은 여기서 세션 종료 투표를 열 수 있고, 투표 중에는 투표 창(S20)을 다시 연다.
 * 열려 있는 동안 이동·전투 입력을 막는다. Esc나 닫기로 닫는다.
 */
UCLASS()
class PADO_API UPDStationPrepWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDStationPrepWidget(const FObjectInitializer& ObjectInitializer);
	void PreviewDepartureRegion(FName RegionId);
	FName GetDeparturePreviewRegion() const { return PreviewDepartureRegionId; }

protected:
	/** 세션 종료 투표 창(S20)이면 참이다. 같은 창 구성에 버튼과 안내만 바꿔 쓴다. */
	virtual bool IsExitVoteView() const { return false; }
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual bool NativeOnHandleBackAction() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;

	/** 이전 에셋의 직렬화 호환 값이다. 현재 버튼 클래스/스타일은 공통 준비 뷰 WBP에서 편집한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Station")
	TSubclassOf<UPDButtonBase> ButtonClass;

private:
	void BuildMenuDepartureLayout();
	void RefreshMenuDeparture();
	void ConfirmDepartureRegion();
	bool bMenuDepartureFlow = false;
	FName PreviewDepartureRegionId;
	FName ConfirmedDepartureRegionId;
	UPROPERTY(Transient) FSlateBrush MenuDepartureBackdrop;
	friend class FPDStationExitVoteTest;
	friend class FPDStationPrepTest;
	friend class FPDStationRegionUITest;
	friend class FPDDesignDViewsTest;
	void BuildPreparationLayout();
	UPROPERTY(Transient) TObjectPtr<class UPDStationPreparationView> PreparationView;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> MemberTemplate;
	UPROPERTY(Transient) TObjectPtr<class USizeBox> PrepMemberTemplate;
	UPROPERTY(Transient) TObjectPtr<class USizeBox> RegionCardTemplate;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> RegionList;
	void RefreshPreparation();
	void FillPreparationMembers();
	void OpenRegionPicker();
	void CloseRegionPicker();
	TArray<FPDStationRegionOption> RegionOptions() const;
	UPROPERTY(Transient) TObjectPtr<class UOverlay> PreparationRoot;
	UPROPERTY(Transient) TObjectPtr<class UBorder> MainPanel;
	UPROPERTY(Transient) TObjectPtr<class UBorder> RegionPicker;
	UPROPERTY(Transient) TObjectPtr<class UPDStationChoiceButton> MapButton;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SelectionHint;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> TeamCount;
	UPROPERTY(Transient) TArray<TObjectPtr<class UPDStationChoiceButton>> RegionCards;
	UPROPERTY(Transient) TObjectPtr<UPDButtonBase> CancelReadyButton;
	/** 하드 참조로 패키징에 포함하며 시안용 초상·맵 이미지를 제공한다. */
	UPROPERTY() TObjectPtr<class UTexture2D> PreparationAtlas;
	int64 RenderedRegionRevision = MIN_int64;
	/** 화면을 뷰모델에 맞춘다. bRebuildMembers가 거짓이면 참가자 줄은 두고 문구·버튼만 고친다. */
	void Refresh(bool bRebuildMembers = true);
	void HandleReadyClicked();
	void HandleVoteEntryClicked();
	void HandleStartClicked();
	void HandleAgreeClicked();
	void HandleDisagreeClicked();
	void HandleHostVoteClicked();
	void HandleCloseClicked();

	UPROPERTY(Transient)
	TObjectPtr<UPDStationViewModel> ViewModel;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> StatusText;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> MemberList;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> NoticeText;

	/** S03: 준비 완료·취소. */
	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> ReadyButton;

	/** S03: 방장은 종료 투표 시작, 투표 중에는 누구나 투표 창 열기. */
	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> VoteEntryButton;

	/** S03: 방장의 게임 시작. */
	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> StartButton;

	/** S20: 일반 참가자의 동의·반대. */
	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> AgreeButton;

	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> DisagreeButton;

	/** S20: 방장의 투표 시작·취소. */
	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> HostVoteButton;

	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> CloseButton;

	FDelegateHandle ViewChangedHandle;
	/** 남은 초를 다시 쓰는 주기 타이머다. 투표나 재요청 대기가 있을 때만 다시 그린다. */
	float CountdownRemaining = 0.f;
};
