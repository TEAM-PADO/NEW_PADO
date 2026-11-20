// Copyright PADO. All Rights Reserved.

#pragma once

#include "UI/PDActivatableWidget.h"
#include "Engine/TimerHandle.h"
#include "Core/Raid/Struct/PDRaidResultPresentation.h"
#include "PDRaidResultWidget.generated.h"

class UBorder;
class UCommonTextBlock;
class UPDButtonBase;
class UPDConfirmDialogWidget;
class UPDRaidDeathCameraModifier;
class UPDRaidResultSubsystem;
struct FPDRaidResultPresentation;

UCLASS()
class PADO_API UPDRaidResultWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDRaidResultWidget(const FObjectInitializer& ObjectInitializer);

	void Setup(bool bExtracted, bool bPartyResolved, bool bShowTransition = true);
	void SetupForLoading(bool bExtracted);
	void SetupForStation(bool bExtracted);
	void CloseForTravel();
	static TSubclassOf<UPDRaidResultWidget> GetPresentationClass();
	static FText ResultText(bool bExtracted);
	static FText ReturnText();

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual bool HandleScreenBackAction() override;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Animation", meta = (ClampMin = "0.01"))
	float FadeInSeconds = 0.15f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Animation", meta = (ClampMin = "0.01"))
	float FadeOutSeconds = 0.25f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Animation", meta = (ClampMin = "0.01"))
	float SuccessTransitionSeconds = 0.65f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Animation", meta = (ClampMin = "0.01"))
	float FailureTransitionSeconds = 0.85f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance") FSlateColor SuccessTitleColor;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance") FSlateColor FailureTitleColor;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance") TArray<FLinearColor> SuccessTransitionColors;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance") TArray<FLinearColor> FailureTransitionColors;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance") FLinearColor FailureDimColor;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance") FLinearColor StationDimColor = FLinearColor::Black;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance") FLinearColor FailureCardColor = FLinearColor::Transparent;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Items", meta = (ClampMin = "1")) float ReturnedCellPitch = 144.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Items", meta = (ClampMin = "1")) int32 MaxReturnedColumns = 6;

private:
	friend class FPDRaidResultPresentationTimingTest;
	enum class EPresentation : uint8 { Spectating, Returning, Loading, Station };
	void Refresh();
	void BuildReturnDetails();
	void RefreshReturnedItems();
	void StartDeathCamera();
	void AdvanceOutcomeTransition(float DeltaSeconds);
	void ClearDeathTransition();
	float OutcomeDuration() const;
	float DismissDuration() const;
	void PlayResultMotion(class UWidgetAnimation* Animation);
	UPROPERTY(Transient, meta=(BindWidgetAnimOptional)) TObjectPtr<class UWidgetAnimation> OutcomeSweep;
	UPROPERTY(Transient, meta=(BindWidgetAnimOptional)) TObjectPtr<class UWidgetAnimation> ResultReveal;
	UPROPERTY(Transient, meta=(BindWidgetAnimOptional)) TObjectPtr<class UWidgetAnimation> ResultDismiss;
	UFUNCTION()
	void HandlePartyChanged();
	void CloseWithFade();
	void HandleContinue();
	void HandleLeave();
	UFUNCTION()
	void HandleLeaveFailed(const FString& Error);
	UFUNCTION()
	void HandleRaidResultChanged(const FPDRaidResultPresentation& Result);

	UPROPERTY(Transient)
	TObjectPtr<UBorder> Card;
	UPROPERTY(Transient)
	TObjectPtr<class UImage> Dim;
	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> Title;
	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> Subtitle;
	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> KillCountText;
	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> PrimaryButton;
	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> LeaveButton;
	TWeakObjectPtr<UPDConfirmDialogWidget> LeaveDialog;
	TWeakObjectPtr<UPDRaidResultSubsystem> RaidResults;
	TWeakObjectPtr<class APDRaidGameState> RaidState;
	UPROPERTY(Transient) TObjectPtr<class UCanvasPanel> TransitionRoot;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> TransitionTitle;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> TransitionBars;
	UPROPERTY(Transient) TObjectPtr<UWidget> LegacyRoot;
	UPROPERTY(Transient) TObjectPtr<class UCanvasPanel> DetailsRoot;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> DetailsTitle;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> DetailsRegion;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> DetailsStats;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> DetailsCount;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> DetailsEmpty;
	UPROPERTY(Transient) TObjectPtr<class UUniformGridPanel> ReturnedGrid;
	UPROPERTY(Transient) TObjectPtr<class UScrollBox> ReturnedScroll;
	UPROPERTY(Transient) TObjectPtr<class USizeBox> ReturnedItemPrototype;
	UPROPERTY(Transient, meta = (BindWidgetOptional)) TObjectPtr<UPDButtonBase> DetailsContinue;
	UPROPERTY(Transient, meta = (BindWidgetOptional)) TObjectPtr<UPDButtonBase> DetailsLeave;
	UPROPERTY(Transient) FPDRaidResultPresentation DisplayedResult;
	int32 ReturnedColumns = 6;

	FTimerHandle CloseTimer;
	TWeakObjectPtr<UPDRaidDeathCameraModifier> DeathCamera;
	TOptional<FLinearColor> AuthoredCardBrushColor;
	float FadeElapsed = 0.0f;
	float TransitionElapsed = 0.0f;
	bool bShowingTransition = false;
	bool bResultConfirmed = false;
	bool bSuccess = false;
	bool bClosing = false;
	bool bLeavePending = false;
	EPresentation Presentation = EPresentation::Spectating;
};
