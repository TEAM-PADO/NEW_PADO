// Copyright PADO. All Rights Reserved.

#include "UI/Save/PDSaveStatusWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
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
	if (!WidgetTree || WidgetTree->RootWidget) return;

	const UPDUITheme* Theme = UPDUITheme::Resolve(this);
	auto* Root = WidgetTree->ConstructWidget<UOverlay>();
	WidgetTree->RootWidget = Root;
	Panel = WidgetTree->ConstructWidget<UBorder>();
	Panel->SetBrushColor(Theme->Dim);
	Panel->SetPadding(FMargin(14.f, 6.f));
	Panel->SetVisibility(ESlateVisibility::Collapsed);
	if (UOverlaySlot* PanelSlot = Root->AddChildToOverlay(Panel))
	{
		PanelSlot->SetHorizontalAlignment(HAlign_Right);
		PanelSlot->SetVerticalAlignment(VAlign_Top);
		PanelSlot->SetPadding(FMargin(0.f, 24.f, 24.f, 0.f));
	}
	Label = WidgetTree->ConstructWidget<UCommonTextBlock>();
	FSlateFontInfo Font = Theme->BodyFont.FontObject ? Theme->BodyFont : Label->GetFont();
	Font.Size = 14;
	Label->SetFont(Font);
	Panel->SetContent(Label);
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
	if (Status == ShownStatus && bHideRetryHint == bShownRetryHintHidden) return;

	ShownStatus = Status;
	bShownRetryHintHidden = bHideRetryHint;
	Panel->SetVisibility(Status == EPDSaveStatus::Hidden ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	const UPDUITheme* Theme = UPDUITheme::Resolve(this);
	const bool bProblem = Status == EPDSaveStatus::Retrying || Status == EPDSaveStatus::Failed;
	Label->SetColorAndOpacity(bProblem ? Theme->Negative : Status == EPDSaveStatus::Saved ? Theme->Positive : Theme->Foreground);
	Label->SetText(GetStatusText(Status, bHideRetryHint));
}
