// Copyright PADO. All Rights Reserved.

#include "UI/Raid/PDRaidResultWidget.h"

#include "Camera/PlayerCameraManager.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDConfirmDialogWidget.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUISubsystem.h"
#include "UI/Raid/PDRaidDeathCameraModifier.h"
#include "UI/Settings/PDSettingsText.h"

#define LOCTEXT_NAMESPACE "PDRaidResult"

UPDRaidResultWidget::UPDRaidResultWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsModal = true;
	bApplyUITheme = true;
}

TSubclassOf<UPDRaidResultWidget> UPDRaidResultWidget::GetPresentationClass()
{
	return LoadClass<UPDRaidResultWidget>(nullptr, TEXT("/Game/PADO/UI/Raid/WBP_RaidResult.WBP_RaidResult_C"));
}

FText UPDRaidResultWidget::ResultText(bool bExtracted)
{
	return bExtracted ? LOCTEXT("Extracted", "탈출 성공") : LOCTEXT("Failed", "레이드 실패");
}

FText UPDRaidResultWidget::ReturnText()
{
	return LOCTEXT("Returning", "정거장으로 복귀 중");
}

void UPDRaidResultWidget::Setup(bool bExtracted, bool bPartyResolved, float DeathTransitionSeconds)
{
	ClearDeathTransition();
	bSuccess = bExtracted;
	Presentation = bPartyResolved ? EPresentation::Returning : EPresentation::Spectating;
	bClosing = false;
	LeaveDialog.Reset();
	FadeElapsed = 0.0f;
	if (UWorld* World = GetWorld(); World && DeathTransitionSeconds > 0.0f && !bExtracted)
	{
		World->GetTimerManager().SetTimer(DeathTransitionTimer, this, &ThisClass::FinishDeathTransition, DeathTransitionSeconds);
		StartDeathCamera();
	}
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	Refresh();
}

void UPDRaidResultWidget::SetupForLoading(bool bExtracted)
{
	Setup(bExtracted, true);
	Presentation = EPresentation::Loading;
	FadeElapsed = FadeInSeconds;
	SetVisibility(ESlateVisibility::HitTestInvisible);
	Refresh();
}

void UPDRaidResultWidget::SetupForStation(bool bExtracted)
{
	Setup(bExtracted, true);
	Presentation = EPresentation::Station;
	FadeElapsed = FadeInSeconds;
	Refresh();
}

TSharedRef<SWidget> UPDRaidResultWidget::RebuildWidget()
{
	Card = PDUIAuthored::Find<UBorder>(*this, TEXT("Border_Dialog"));
	Dim = PDUIAuthored::Find<UImage>(*this, TEXT("Image_Dim"));
	Title = PDUIAuthored::Find<UCommonTextBlock>(*this, TEXT("Text_Title"));
	Subtitle = PDUIAuthored::Find<UCommonTextBlock>(*this, TEXT("Text_Body"));
	PrimaryButton = PDUIAuthored::Find<UPDButtonBase>(*this, TEXT("Button_Confirm"));
	LeaveButton = PDUIAuthored::Find<UPDButtonBase>(*this, TEXT("Button_Cancel"));
	if (auto* Countdown = PDUIAuthored::Find<UCommonTextBlock>(*this, TEXT("Text_Countdown")))
	{
		Countdown->SetVisibility(ESlateVisibility::Collapsed);
	}
	return Super::RebuildWidget();
}

void UPDRaidResultWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (PrimaryButton) PrimaryButton->OnClicked().AddUObject(this, &ThisClass::HandleContinue);
	if (LeaveButton) LeaveButton->OnClicked().AddUObject(this, &ThisClass::HandleLeave);
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->OnGameExitFailed.AddUniqueDynamic(this, &ThisClass::HandleLeaveFailed);
		}
	}
	StartDeathCamera();
	Refresh();
}

void UPDRaidResultWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(CloseTimer);
	ClearDeathTransition();
	if (PrimaryButton) PrimaryButton->OnClicked().RemoveAll(this);
	if (LeaveButton) LeaveButton->OnClicked().RemoveAll(this);
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->OnGameExitFailed.RemoveDynamic(this, &ThisClass::HandleLeaveFailed);
		}
	}
	Super::NativeDestruct();
}

void UPDRaidResultWidget::NativeOnDeactivated()
{
	ClearDeathTransition();
	Super::NativeOnDeactivated();
}

void UPDRaidResultWidget::StartDeathCamera()
{
	if (!DeathTransitionTimer.IsValid() || DeathCamera.IsValid()) return;
	const APlayerController* Controller = GetOwningPlayer();
	APlayerCameraManager* Camera = Controller ? Controller->PlayerCameraManager.Get() : nullptr;
	if (Camera)
	{
		DeathCamera = Cast<UPDRaidDeathCameraModifier>(Camera->AddNewCameraModifier(UPDRaidDeathCameraModifier::StaticClass()));
		if (UPDRaidDeathCameraModifier* Modifier = DeathCamera.Get()) Modifier->HoldLastView();
	}
}

void UPDRaidResultWidget::ClearDeathTransition()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(DeathTransitionTimer);
	DeathTransitionTimer.Invalidate();
	if (UPDRaidDeathCameraModifier* Modifier = DeathCamera.Get()) Modifier->ReleaseView();
	DeathCamera.Reset();
}

void UPDRaidResultWidget::FinishDeathTransition()
{
	ClearDeathTransition();
	if (Title) Title->SetVisibility(ESlateVisibility::Collapsed);
	if (Dim) Dim->SetColorAndOpacity(FLinearColor::Black);
	CloseWithFade();
}

void UPDRaidResultWidget::Refresh()
{
	SetRenderOpacity(1.0f);
	const bool bSpectating = Presentation == EPresentation::Spectating;
	const bool bCanChoose = bSuccess && bSpectating;
	const bool bAtStation = Presentation == EPresentation::Station;
	if (Dim)
	{
		Dim->SetVisibility(Presentation == EPresentation::Loading ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		const FLinearColor RaidDim = bSuccess ? UPDUITheme::Resolve(this)->Dim : FLinearColor(0.0f, 0.0f, 0.0f, 0.25f);
		Dim->SetColorAndOpacity(bAtStation ? FLinearColor::Black : RaidDim);
	}
	if (Card)
	{
		if (!AuthoredCardBrushColor.IsSet()) AuthoredCardBrushColor = Card->GetBrushColor();
		Card->SetBrushColor(bSuccess ? AuthoredCardBrushColor.GetValue() : FLinearColor::Transparent);
		Card->SetRenderOpacity(FMath::Min(FadeElapsed / FadeInSeconds, 1.0f));
	}
	if (Title)
	{
		Title->SetText(ResultText(bSuccess));
		Title->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	if (Subtitle)
	{
		Subtitle->SetText(bSpectating ? LOCTEXT("Spectating", "동료를 관전합니다") : ReturnText());
		Subtitle->SetVisibility(!bSuccess ? ESlateVisibility::Collapsed
			: bAtStation ? ESlateVisibility::Hidden : ESlateVisibility::SelfHitTestInvisible);
	}
	if (PrimaryButton)
	{
		PrimaryButton->SetButtonText(bAtStation ? LOCTEXT("Continue", "계속") : LOCTEXT("Spectate", "관전하기"));
		PrimaryButton->SetIsEnabled(true);
		PrimaryButton->SetVisibility(!bSuccess ? ESlateVisibility::Collapsed
			: bCanChoose || bAtStation ? ESlateVisibility::Visible : ESlateVisibility::Hidden);
	}
	if (LeaveButton)
	{
		LeaveButton->SetButtonText(PDSettingsText::Get(TEXT("GameMenu.LeaveRaid")));
		const bool bCanLeaveAlone = GetWorld() && GetWorld()->GetNetMode() == NM_Client;
		LeaveButton->SetIsEnabled(true);
		LeaveButton->SetVisibility(bCanChoose && bCanLeaveAlone ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
}

UWidget* UPDRaidResultWidget::NativeGetDesiredFocusTarget() const
{
	return PrimaryButton && PrimaryButton->IsVisible() ? PrimaryButton.Get() : nullptr;
}

void UPDRaidResultWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (bClosing)
	{
		FadeElapsed += InDeltaTime;
		SetRenderOpacity(1.0f - FMath::Min(FadeElapsed / FadeOutSeconds, 1.0f));
	}
	else if (Card && FadeElapsed < FadeInSeconds)
	{
		FadeElapsed += InDeltaTime;
		// The dim layer covers the camera immediately while the card fades in.
		Card->SetRenderOpacity(FMath::Min(FadeElapsed / FadeInSeconds, 1.0f));
	}
}

void UPDRaidResultWidget::HandleContinue()
{
	if (!bSuccess || bClosing || (Presentation != EPresentation::Spectating && Presentation != EPresentation::Station))
	{
		return;
	}
	if (Presentation == EPresentation::Spectating)
	{
		ULocalPlayer* Player = GetOwningLocalPlayer();
		if (UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr)
		{
			UI->AcknowledgeRaidResult();
		}
	}
	CloseWithFade();
}

void UPDRaidResultWidget::CloseWithFade()
{
	bClosing = true;
	FadeElapsed = 0.0f;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(CloseTimer, FTimerDelegate::CreateWeakLambda(this, [this]
		{
			SetRenderOpacity(0.0f);
			if (!bSuccess)
			{
				ULocalPlayer* Player = GetOwningLocalPlayer();
				if (UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr)
				{
					UI->DismissRaidResult();
					return;
				}
			}
			DeactivateWidget();
		}), FadeOutSeconds, false);
	}
	else
	{
		DeactivateWidget();
	}
}

void UPDRaidResultWidget::HandleLeave()
{
	ULocalPlayer* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (!bSuccess || Presentation != EPresentation::Spectating || bClosing
		|| !GetWorld() || GetWorld()->GetNetMode() != NM_Client || !UI || !UI->CanLeaveRaid())
	{
		return;
	}

	FPDConfirmDialogArgs Args;
	Args.Title = PDSettingsText::Get(TEXT("GameMenu.LeaveRaid"));
	Args.Body = PDSettingsText::Get(TEXT("GameMenu.LeaveRaidExtracted"));
	Args.ConfirmText = PDSettingsText::Get(TEXT("GameMenu.ExitProceed"));
	Args.CancelText = PDSettingsText::Get(PDSettingsText::Key::DialogCancel);
	Args.OnClosed = [WeakThis = TWeakObjectPtr<ThisClass>(this), WeakUI = TWeakObjectPtr<UPDUISubsystem>(UI)](EPDConfirmDialogResult Result)
	{
		ThisClass* Widget = WeakThis.Get();
		UPDUISubsystem* OwnerUI = WeakUI.Get();
		if (!Widget) return;
		Widget->LeaveDialog.Reset();
		if (OwnerUI && Result == EPDConfirmDialogResult::Confirmed)
		{
			Widget->LeaveButton->SetIsEnabled(false);
			if (!OwnerUI->RequestGameExit(false)) Widget->HandleLeaveFailed(FString());
		}
	};
	LeaveDialog = UI->ShowConfirmDialog(MoveTemp(Args));
}

void UPDRaidResultWidget::HandleLeaveFailed(const FString& Error)
{
	if (!LeaveButton || LeaveButton->GetIsEnabled()) return;
	LeaveButton->SetIsEnabled(true);
	ULocalPlayer* Player = GetOwningLocalPlayer();
	if (UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr)
	{
		FPDConfirmDialogArgs Args;
		Args.Title = PDSettingsText::Get(TEXT("GameMenu.ExitFailedTitle"));
		Args.Body = Error.IsEmpty() ? PDSettingsText::Get(TEXT("GameMenu.ExitFailedBody")) : FText::FromString(Error);
		Args.ConfirmText = PDSettingsText::Get(TEXT("GameMenu.Close"));
		Args.OnClosed = [WeakThis = TWeakObjectPtr<ThisClass>(this)](EPDConfirmDialogResult)
		{
			if (ThisClass* Widget = WeakThis.Get()) Widget->LeaveDialog.Reset();
		};
		LeaveDialog = UI->ShowConfirmDialog(MoveTemp(Args));
	}
}

void UPDRaidResultWidget::CloseForTravel()
{
	ClearDeathTransition();
	if (UPDConfirmDialogWidget* Dialog = LeaveDialog.Get())
	{
		ULocalPlayer* Player = GetOwningLocalPlayer();
		if (UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr)
		{
			UI->RemoveWidget(Dialog);
		}
	}
	LeaveDialog.Reset();
}

#undef LOCTEXT_NAMESPACE
