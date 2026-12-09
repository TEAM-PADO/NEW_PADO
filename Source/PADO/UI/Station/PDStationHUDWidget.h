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
 * 메뉴형 정거장은 홈에서 목적지를 선택하고 인벤토리 준비 화면을 연다.
 * WBP_StationHUD가 정거장 틀을 소유하고 기존 공통 RaidHUD를 합성한다.
 */
UCLASS()
class PADO_API UPDStationHUDWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDStationHUDWidget(const FObjectInitializer& ObjectInitializer);
	static class ACameraActor* FindMenuCamera(const UObject* Context);
	void ShowStationSection(bool bTraders) { ShowTraderDirectory(bTraders); }
	bool IsHomeSection() const { return !bTraderDirectoryOpen; }
	virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Station") TSubclassOf<class UPDStationMemberWidget> MemberRowClass;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Station") TMap<FName,TObjectPtr<class UTexture2D>> ObjectivePortraits;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual bool HandleScreenBackAction() override;

private:
	friend class FPDStationRegionUITest;
	friend class FPDDesignDViewsTest;
	void Refresh();
	/** 새 종료 투표가 시작되면 투표 창(S20)을 한 번 연다. 닫아도 같은 투표에는 다시 열지 않는다. */
	void OpenExitVoteOnce();
	void RefreshVoteAudio();
	void RefreshBanner();
	void ExpireHostReadyBanner();
	void InitializeMenuHub();
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Station")
	TSubclassOf<class UPDStationOutfitWidget> OutfitScreenClass;
	void RefreshMenuHub();
	void RefreshMenuDestinations();
	void SelectMenuDestination(int32 Index);
	void RefreshQuestNotifications();
	bool BindQuestInventory();
	UFUNCTION() void HandleQuestInventoryChanged();
	TWeakObjectPtr<class UPDInventoryComponent> QuestInventory;
	TMap<FName, TWeakObjectPtr<class UPDButtonBase>> ObjectiveQuestButtons;
	void UpdateTraderMarkers(const FGeometry& Geometry);
	void UpdatePlayerNames(const FGeometry& Geometry);
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> PlayerNameTemplate;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonTextBlock>> PlayerNameLabels;
	TArray<TWeakObjectPtr<AActor>> TraderEntrances;
	void EstablishMenuCamera();
	void ShowTraderDirectory(bool bShow);
	class ACameraActor* GetHomePresentationCamera();
	bool bTraderDirectoryOpen = false;
	TWeakObjectPtr<class ACameraActor> MenuCamera;
	TWeakObjectPtr<class ACameraActor> HomePresentationCamera;
	/** 늦은 ClientRestart가 메뉴 시점을 Pawn 카메라로 덮어쓰지 않도록 HUD 동안만 보관합니다. */
	TWeakObjectPtr<class APlayerController> MenuCameraController;
	bool bPreviousAutoManageCamera = true;
	TWeakObjectPtr<class UPDServiceComponent> MenuServices;
	FDelegateHandle MenuServiceChangedHandle;
	bool bMenuCameraEstablished = false;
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
	/** 원정대 제목 오른쪽의 준비 칸 줄(선택). 안의 ReadySegmentTemplate(Image_On·Image_Off)을 멤버 수만큼 복제한다. */
	UPROPERTY(Transient) TObjectPtr<class UHorizontalBox> ReadySegmentList;
	UPROPERTY(Transient) TObjectPtr<class UWidget> ReadySegmentTemplate;
	UPROPERTY(Transient) TArray<TObjectPtr<class UWidget>> ReadySegments;
	void RefreshReadySegments();
	/** 정거장 대기 중 StatusText에 넣을 문구: 아직 준비하지 않은 사람 이름, 모두 준비했으면 출격 안내. */
	FText MakeReadyWaitingText() const;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UBorder> Banner;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UCommonTextBlock> BannerText;

	FDelegateHandle ViewChangedHandle;
};
