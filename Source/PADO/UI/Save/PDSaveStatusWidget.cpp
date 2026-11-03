// Copyright PADO. All Rights Reserved.

#include "UI/Save/PDSaveStatusWidget.h"

#include "UI/Common/PDUIAuthoredLayout.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Engine/LocalPlayer.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUISubsystem.h"
#include "UI/Save/ViewModel/PDSaveStatusViewModel.h"
#include "UI/Settings/PDSettingsText.h"

FText UPDSaveStatusWidget::GetStatusText(const EPDSaveStatus Status, const bool bHideRetryHint)
{
	switch (Status)
	{
	case EPDSaveStatus::Saving: return PDSettingsText::Get(TEXT("Save.Saving"));
	case EPDSaveStatus::Retrying: return PDSettingsText::Get(TEXT("Save.Retrying"));
	case EPDSaveStatus::Failed: return PDSettingsText::Get(bHideRetryHint ? TEXT("Save.Failed") : TEXT("Save.FailedRetryHint"));
	case EPDSaveStatus::Saved: return PDSettingsText::Get(TEXT("Save.Saved"));
	case EPDSaveStatus::Waiting: return PDSettingsText::Get(TEXT("Save.Waiting"));
	default: return FText::GetEmpty();
	}
}

void UPDSaveStatusWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

TSharedRef<SWidget> UPDSaveStatusWidget::RebuildWidget()
{
	SetVisibility(ESlateVisibility::HitTestInvisible);
	PDUIAuthored::Install(*this,TEXT("/Game/PADO/UI/Save/WBP_SaveStatus.WBP_SaveStatus_C"));
	Panel=PDUIAuthored::Find<UBorder>(*this,TEXT("Panel"));
	Label=PDUIAuthored::Find<UCommonTextBlock>(*this,TEXT("Label"));
	// A rebuilt view must redraw the current state even if the VM did not change.
	bRefreshStatus=true;
	return Super::RebuildWidget();
}

void UPDSaveStatusWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!Panel || !Label) return;

	const ULocalPlayer* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (!ViewModel.IsValid() && UI) ViewModel = UI->FindOrCreateViewModel<UPDSaveStatusViewModel>();
	const EPDSaveStatus Status = ViewModel.IsValid() ? ViewModel->GetStatus() : EPDSaveStatus::Hidden;
	const bool bHideRetryHint = !UI || !UI->IsGameplayWorld() || UI->IsInRaid();
	if (!bRefreshStatus && Status == ShownStatus && bHideRetryHint == bShownRetryHintHidden) return;
	bRefreshStatus=false;

	ShownStatus = Status;
	bShownRetryHintHidden = bHideRetryHint;
	Panel->SetVisibility(Status == EPDSaveStatus::Hidden ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	const UPDUITheme* Theme = UPDUITheme::Resolve(this);
	const bool bProblem = Status == EPDSaveStatus::Retrying || Status == EPDSaveStatus::Failed;
	Label->SetColorAndOpacity(bProblem ? Theme->Negative : Status == EPDSaveStatus::Saved ? Theme->Positive : Theme->Foreground);
	Label->SetText(GetStatusText(Status, bHideRetryHint));
}
