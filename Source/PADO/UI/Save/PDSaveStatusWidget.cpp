// Copyright PADO. All Rights Reserved.

#include "UI/Save/PDSaveStatusWidget.h"

#include "UI/Common/PDUIAuthoredLayout.h"
#include "Components/Border.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/LocalPlayer.h"
#include "UI/PDUISubsystem.h"
#include "UI/Save/ViewModel/PDSaveStatusViewModel.h"
#include "UI/Settings/PDSettingsText.h"
#include "Widgets/SWidget.h"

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
	StatusIcons=PDUIAuthored::Find<UWidgetSwitcher>(*this,TEXT("StatusIcons"));
	// A rebuilt view must redraw the current state even if the VM did not change.
	bRefreshStatus=true;
	return Super::RebuildWidget();
}

void UPDSaveStatusWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!Panel || !StatusIcons) return;

	const ULocalPlayer* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (!ViewModel.IsValid() && UI) ViewModel = UI->FindOrCreateViewModel<UPDSaveStatusViewModel>();
	const EPDSaveStatus Status = ViewModel.IsValid() ? ViewModel->GetStatus() : EPDSaveStatus::Hidden;
	const bool bHideRetryHint = !UI || !UI->IsGameplayWorld() || UI->IsInRaid();
	if (!bRefreshStatus && Status == ShownStatus && bHideRetryHint == bShownRetryHintHidden) return;
	bRefreshStatus=false;

	ApplyStatus(Status, bHideRetryHint);
}

void UPDSaveStatusWidget::ApplyStatus(const EPDSaveStatus Status, const bool bHideRetryHint)
{
	if (!Panel || !StatusIcons) return;
	ShownStatus = Status;
	bShownRetryHintHidden = bHideRetryHint;
	const TCHAR* IconName = nullptr;
	switch (Status)
	{
	case EPDSaveStatus::Saving: IconName = TEXT("SavingIcon"); break;
	case EPDSaveStatus::Retrying: IconName = TEXT("RetryingIcon"); break;
	case EPDSaveStatus::Failed: IconName = TEXT("FailedIcon"); break;
	case EPDSaveStatus::Saved: IconName = TEXT("SavedIcon"); break;
	default: break; // Hidden and not-yet-scheduled NPC saves have no corner indicator.
	}
	Panel->SetVisibility(IconName ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (IconName) StatusIcons->SetActiveWidget(GetWidgetFromName(IconName));
#if WITH_ACCESSIBILITY
	if (const auto Accessible = GetAccessibleWidget())
		Accessible->SetAccessibleBehavior(EAccessibleBehavior::Custom, GetStatusText(Status, bHideRetryHint), EAccessibleType::Main);
#endif
}
