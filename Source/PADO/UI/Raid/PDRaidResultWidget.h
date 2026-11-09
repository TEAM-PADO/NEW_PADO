// Copyright PADO. All Rights Reserved.

#pragma once

#include "UI/PDActivatableWidget.h"
#include "Engine/TimerHandle.h"
#include "PDRaidResultWidget.generated.h"

class UBorder;
class UCommonTextBlock;
class UPDButtonBase;
class UPDConfirmDialogWidget;
class UPDRaidDeathCameraModifier;

UCLASS()
class PADO_API UPDRaidResultWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDRaidResultWidget(const FObjectInitializer& ObjectInitializer);

	void Setup(bool bExtracted, bool bPartyResolved, float DeathTransitionSeconds = 0.0f);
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
	virtual void NativeOnDeactivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Animation", meta = (ClampMin = "0.01"))
	float FadeInSeconds = 0.15f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Animation", meta = (ClampMin = "0.01"))
	float FadeOutSeconds = 0.25f;

private:
	enum class EPresentation : uint8 { Spectating, Returning, Loading, Station };
	void Refresh();
	void StartDeathCamera();
	void FinishDeathTransition();
	void ClearDeathTransition();
	void CloseWithFade();
	void HandleContinue();
	void HandleLeave();
	UFUNCTION()
	void HandleLeaveFailed(const FString& Error);

	UPROPERTY(Transient)
	TObjectPtr<UBorder> Card;
	UPROPERTY(Transient)
	TObjectPtr<class UImage> Dim;
	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> Title;
	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> Subtitle;
	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> PrimaryButton;
	UPROPERTY(Transient)
	TObjectPtr<UPDButtonBase> LeaveButton;
	TWeakObjectPtr<UPDConfirmDialogWidget> LeaveDialog;

	FTimerHandle CloseTimer;
	FTimerHandle DeathTransitionTimer;
	TWeakObjectPtr<UPDRaidDeathCameraModifier> DeathCamera;
	TOptional<FLinearColor> AuthoredCardBrushColor;
	float FadeElapsed = 0.0f;
	bool bSuccess = false;
	bool bClosing = false;
	EPresentation Presentation = EPresentation::Spectating;
};
