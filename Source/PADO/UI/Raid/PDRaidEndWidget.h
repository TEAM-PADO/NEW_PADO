#pragma once

#include "Core/Raid/Struct/PDRaidResultPresentation.h"
#include "UI/PDActivatableWidget.h"
#include "PDRaidEndWidget.generated.h"

class UCommonTextBlock;
class UPDButtonBase;
class UPDRaidResultSubsystem;
class USizeBox;
class UUniformGridPanel;
class UVerticalBox;

enum class EPDRaidEndScreen : uint8 { Outcome, Spectator, Debrief };

/** Each screen has its own authored WBP. The native class supplies result data and actions. */
UCLASS(Abstract)
class PADO_API UPDRaidEndWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	void Setup(EPDRaidEndScreen InScreen, FGuid InRaidId, bool bInExtracted);
	void RefreshParty();

protected:
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual bool HandleScreenBackAction() override { return true; }

	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance")
	FSlateColor SuccessColor = FSlateColor(FLinearColor::White);
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance")
	FSlateColor FailureColor = FSlateColor(FLinearColor::White);

private:
	friend class FPDRaidEndWidgetTest;
	UFUNCTION()
	void HandleResultChanged(const FPDRaidResultPresentation& Result);
	void HandleAction();
	void RefreshDebriefAction();
	void RefreshSpectator();
	const APlayerState* GetViewedPlayer() const;
	void RefreshResult(const FPDRaidResultPresentation& Result);

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> RegionText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> OutcomeText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> StatsText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> CargoText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> PartyText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> PartyRecords;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> ReturnedSection;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> LostSection;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> ReturnedHeading;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> EmptyItemsText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> SpectatorName;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCommonTextBlock> SpectatorStatus;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPDButtonBase> ActionButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UUniformGridPanel> ReturnedGrid;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UUniformGridPanel> LostGrid;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<USizeBox> ReturnedItemPrototype;

	TWeakObjectPtr<UPDRaidResultSubsystem> Results;
	TWeakObjectPtr<const APlayerState> LastViewedPlayer;
	FGuid RaidId;
	EPDRaidEndScreen Screen = EPDRaidEndScreen::Outcome;
	bool bExtracted = false;
	bool bConfirmed = false;
	bool bWaitingForFinisher = false;
	int32 ReturnedColumns = 1;
	int32 LostColumns = 1;
};
