// Copyright PADO. All Rights Reserved.

#include "UI/Raid/PDRaidResultWidget.h"

#include "Camera/PlayerCameraManager.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/CanvasPanel.h"
#include "Animation/WidgetAnimation.h"
#include "Components/ScrollBox.h"
#include "Core/Raid/PDRaidResultSubsystem.h"
#include "Core/Raid/PDRaidGameState.h"
#include "UI/PDUILog.h"
#include "Engine/GameInstance.h"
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
	bIsBackHandler = true;
	bApplyUITheme = false;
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

void UPDRaidResultWidget::Setup(bool bExtracted, bool bPartyResolved, bool bShowTransition)
{
	StopAllAnimations();
	ClearDeathTransition();
	bSuccess = bExtracted;
	Presentation = bPartyResolved ? EPresentation::Returning : EPresentation::Spectating;
	bClosing = false;
	LeaveDialog.Reset();
	FadeElapsed = 0.0f;
	TransitionElapsed = 0.0f;
	bShowingTransition = bShowTransition;
	bResultConfirmed = false;
	StartDeathCamera();
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	Refresh();
	PlayResultMotion(bShowingTransition ? OutcomeSweep.Get() : ResultReveal.Get());
	UE_LOG(LogPDUI, Log, TEXT("Raid outcome transition started: Success=%d PartyResolved=%d"), bSuccess, bPartyResolved);
}

void UPDRaidResultWidget::SetupForLoading(bool bExtracted)
{
	Setup(bExtracted, true, false);
	Presentation = EPresentation::Loading;
	FadeElapsed = FadeInSeconds;
	SetVisibility(ESlateVisibility::HitTestInvisible);
	Refresh();
}

void UPDRaidResultWidget::SetupForStation(bool bExtracted)
{
	Setup(bExtracted, true, false);
	Presentation = EPresentation::Station;
	FadeElapsed = FadeInSeconds;
	Refresh();
}

TSharedRef<SWidget> UPDRaidResultWidget::RebuildWidget()
{
	PDUIAuthored::Install(*this, TEXT("/Game/PADO/UI/Raid/WBP_RaidResult.WBP_RaidResult_C"));
	Card = PDUIAuthored::Find<UBorder>(*this, TEXT("Border_Dialog"));
	Dim = PDUIAuthored::Find<UImage>(*this, TEXT("Image_Dim"));
	Title = PDUIAuthored::Find<UCommonTextBlock>(*this, TEXT("Text_Title"));
	Subtitle = PDUIAuthored::Find<UCommonTextBlock>(*this, TEXT("Text_Body"));
	// Reuse the existing secondary line in the authored card.
	KillCountText = PDUIAuthored::Find<UCommonTextBlock>(*this, TEXT("Text_Countdown"));
	PrimaryButton = PDUIAuthored::Find<UPDButtonBase>(*this, TEXT("Button_Confirm"));
	LeaveButton = PDUIAuthored::Find<UPDButtonBase>(*this, TEXT("Button_Cancel"));
	BuildReturnDetails();
	return Super::RebuildWidget();
}

void UPDRaidResultWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (PrimaryButton) PrimaryButton->OnClicked().AddUObject(this, &ThisClass::HandleContinue);
	if (LeaveButton) LeaveButton->OnClicked().AddUObject(this, &ThisClass::HandleLeave);
	if (DetailsContinue) DetailsContinue->OnClicked().AddUObject(this, &ThisClass::HandleContinue);
	if (DetailsLeave) DetailsLeave->OnClicked().AddUObject(this, &ThisClass::HandleLeave);
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->OnGameExitFailed.AddUniqueDynamic(this, &ThisClass::HandleLeaveFailed);
		}
	}
	StartDeathCamera();
	Refresh();
	if(bShowingTransition) PlayResultMotion(OutcomeSweep);
}

void UPDRaidResultWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(CloseTimer);
	ClearDeathTransition();
	if (PrimaryButton) PrimaryButton->OnClicked().RemoveAll(this);
	if (LeaveButton) LeaveButton->OnClicked().RemoveAll(this);
	if (DetailsContinue) DetailsContinue->OnClicked().RemoveAll(this);
	if (DetailsLeave) DetailsLeave->OnClicked().RemoveAll(this);
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->OnGameExitFailed.RemoveDynamic(this, &ThisClass::HandleLeaveFailed);
		}
	}
	Super::NativeDestruct();
}

void UPDRaidResultWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	if (APDRaidGameState* State = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr)
	{
		RaidState = State;
		State->OnRaidParticipantsChanged.AddUniqueDynamic(this, &ThisClass::HandlePartyChanged);
		HandlePartyChanged();
	}
	FPDRaidResultPresentation Result;
	if (UGameInstance* Instance = GetGameInstance<UGameInstance>())
	{
		if (UPDRaidResultSubsystem* Results = Instance->GetSubsystem<UPDRaidResultSubsystem>())
		{
			RaidResults = Results;
			Results->GetLatestResult(Result);
			Results->OnRaidResultChanged.AddUniqueDynamic(this, &ThisClass::HandleRaidResultChanged);
		}
	}
	HandleRaidResultChanged(Result);
}

void UPDRaidResultWidget::NativeOnDeactivated()
{
	if (UPDRaidResultSubsystem* Results = RaidResults.Get())
	{
		Results->OnRaidResultChanged.RemoveDynamic(this, &ThisClass::HandleRaidResultChanged);
	}
	RaidResults.Reset();
	if (APDRaidGameState* State = RaidState.Get()) State->OnRaidParticipantsChanged.RemoveDynamic(this, &ThisClass::HandlePartyChanged);
	RaidState.Reset();
	ClearDeathTransition();
	Super::NativeOnDeactivated();
}

void UPDRaidResultWidget::HandleRaidResultChanged(const FPDRaidResultPresentation& Result)
{
	DisplayedResult = Result;
	RefreshReturnedItems();
	if (KillCountText)
	{
		KillCountText->SetText(Result.bHasKillCount
			? FText::Format(LOCTEXT("AIKillCount", "AI 처치 {0}킬"), FText::AsNumber(Result.KillCount))
			: LOCTEXT("AIKillCountUnavailable", "AI 처치 —"));
	}
}

void UPDRaidResultWidget::StartDeathCamera()
{
	if (!bShowingTransition || bSuccess || DeathCamera.IsValid()) return;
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
	if (UPDRaidDeathCameraModifier* Modifier = DeathCamera.Get()) Modifier->ReleaseView();
	DeathCamera.Reset();
}

void UPDRaidResultWidget::PlayResultMotion(UWidgetAnimation* Animation)
{
	if(!Animation) return;
	StopAnimation(Animation);
	PlayAnimation(Animation,0.f,1,EUMGSequencePlayMode::Forward,1.f,false);
}

float UPDRaidResultWidget::OutcomeDuration() const
{
	return OutcomeSweep ? FMath::Max(UE_SMALL_NUMBER,OutcomeSweep->GetEndTime()-OutcomeSweep->GetStartTime())
		: bSuccess ? SuccessTransitionSeconds : FailureTransitionSeconds;
}

float UPDRaidResultWidget::DismissDuration() const
{
	return ResultDismiss ? FMath::Max(UE_SMALL_NUMBER,ResultDismiss->GetEndTime()-ResultDismiss->GetStartTime()) : FadeOutSeconds;
}

void UPDRaidResultWidget::AdvanceOutcomeTransition(float DeltaSeconds)
{
	if (!bShowingTransition) return;
	TransitionElapsed += FMath::Max(0.f, DeltaSeconds);
	const float Duration = OutcomeDuration();
	if (TransitionElapsed < Duration) return;
	bShowingTransition = false;
	FadeElapsed = 0.f;
	ClearDeathTransition();
	Refresh();
	PlayResultMotion(ResultReveal);
	if (DetailsContinue && GetOwningPlayer()) DetailsContinue->SetUserFocus(GetOwningPlayer());
	UE_LOG(LogPDUI, Log, TEXT("Raid result card shown: Success=%d TransitionSeconds=%.3f"), bSuccess, TransitionElapsed);
}

void UPDRaidResultWidget::HandlePartyChanged()
{
	const APDRaidGameState* State = RaidState.Get();
	if (!State || Presentation == EPresentation::Station || Presentation == EPresentation::Loading) return;
	const bool bResolved = !State->GetRaidParticipants().ContainsByPredicate([](const FPDRaidParticipant& Participant)
	{
		return Participant.State == EPDRaidParticipantState::Active || Participant.State == EPDRaidParticipantState::Extracting;
	});
	const EPresentation Next = bResolved ? EPresentation::Returning : EPresentation::Spectating;
	if (Presentation != Next) { Presentation = Next; Refresh(); }
}

void UPDRaidResultWidget::Refresh()
{
	if(!ResultReveal) SetRenderOpacity(1.0f);
	const bool bSpectating = Presentation == EPresentation::Spectating;
	const bool bCanChoose = bSuccess && bSpectating;
	const bool bAtStation = Presentation == EPresentation::Station;
	const bool bLoading = Presentation == EPresentation::Loading;
	if (LegacyRoot) LegacyRoot->SetVisibility(bLoading ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (DetailsRoot)
	{
		DetailsRoot->SetVisibility(bLoading || bShowingTransition ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
		if(!ResultReveal) DetailsRoot->SetRenderOpacity(bAtStation ? 1.f : FMath::Min(FadeElapsed / FadeInSeconds, 1.f));
	}
	if (TransitionRoot) TransitionRoot->SetVisibility(bShowingTransition ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (TransitionTitle) TransitionTitle->SetText(ResultText(bSuccess));
	for (int32 Index = 0; Index < TransitionBars.Num(); ++Index)
	{
		const auto& Colors = bSuccess ? SuccessTransitionColors : FailureTransitionColors;
		if (!Colors.IsEmpty()) TransitionBars[Index]->SetBrushColor(Colors[Index % Colors.Num()]);
	}
	if (DetailsTitle)
	{
		DetailsTitle->SetText(ResultText(bSuccess));
		DetailsTitle->SetColorAndOpacity(bSuccess ? SuccessTitleColor : FailureTitleColor);
	}
	if (DetailsContinue)
	{
		DetailsContinue->SetButtonText(bResultConfirmed ? LOCTEXT("WaitingForParty", "동료 확인 대기 중")
			: bAtStation ? LOCTEXT("Continue", "계속")
			: bSpectating ? LOCTEXT("Spectate", "관전하기") : LOCTEXT("ConfirmReturn", "확인 후 복귀"));
		DetailsContinue->SetIsEnabled(!bShowingTransition && !bResultConfirmed && !bLoading);
	}
	if (DetailsLeave)
	{
		DetailsLeave->SetButtonText(PDSettingsText::Get(TEXT("GameMenu.LeaveRaid")));
		DetailsLeave->SetVisibility(bCanChoose && GetWorld() && GetWorld()->GetNetMode() == NM_Client
			? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (Dim)
	{
		Dim->SetVisibility(Presentation == EPresentation::Loading ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		const FLinearColor RaidDim = bSuccess ? UPDUITheme::Resolve(this)->Dim : FailureDimColor;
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
	if (KillCountText)
	{
		KillCountText->SetVisibility(Presentation == EPresentation::Loading
			? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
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
	if (bShowingTransition) return nullptr;
	if (Presentation != EPresentation::Loading) return DetailsContinue;
	return !bShowingTransition && PrimaryButton && PrimaryButton->IsVisible() ? PrimaryButton.Get() : nullptr;
}

bool UPDRaidResultWidget::NativeOnHandleBackAction()
{
	// Escape cannot dismiss the only confirmation surface or click through a transition.
	return true;
}

void UPDRaidResultWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	AdvanceOutcomeTransition(InDeltaTime);
	if (ReturnedScroll && Presentation != EPresentation::Loading)
	{
		const float Width = ReturnedScroll->GetCachedGeometry().GetLocalSize().X;
		const int32 Columns = FMath::Clamp(FMath::FloorToInt(Width / FMath::Max(1.f, ReturnedCellPitch)), 1, FMath::Max(1, MaxReturnedColumns));
		if (Width > 0.f && ReturnedColumns != Columns)
		{
			ReturnedColumns = Columns;
			RefreshReturnedItems();
		}
	}
	if (bClosing)
	{
		FadeElapsed += InDeltaTime;
		if(!ResultDismiss) SetRenderOpacity(1.0f - FMath::Min(FadeElapsed / FadeOutSeconds, 1.0f));
	}
	else if (!bShowingTransition && FadeElapsed < FadeInSeconds)
	{
		FadeElapsed += InDeltaTime;
		// The dim layer covers the camera immediately while the card fades in.
		if (Card) Card->SetRenderOpacity(FMath::Min(FadeElapsed / FadeInSeconds, 1.0f));
		if (DetailsRoot && !ResultReveal) DetailsRoot->SetRenderOpacity(FMath::Min(FadeElapsed / FadeInSeconds, 1.0f));
	}
}

void UPDRaidResultWidget::HandleContinue()
{
	if (bClosing || bShowingTransition || bResultConfirmed || Presentation == EPresentation::Loading)
	{
		return;
	}
	if (Presentation != EPresentation::Station)
	{
		ULocalPlayer* Player = GetOwningLocalPlayer();
		if (UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr)
		{
			UI->AcknowledgeRaidResult();
		}
		bResultConfirmed = true;
		UE_LOG(LogPDUI, Log, TEXT("Raid result card confirmed: Success=%d Spectating=%d"), bSuccess, Presentation == EPresentation::Spectating);
		if (Presentation == EPresentation::Returning) { Refresh(); return; }
	}
	CloseWithFade();
}

void UPDRaidResultWidget::CloseWithFade()
{
	bClosing = true;
	FadeElapsed = 0.0f;
	PlayResultMotion(ResultDismiss);
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(CloseTimer, FTimerDelegate::CreateWeakLambda(this, [this]
		{
			if(!ResultDismiss) SetRenderOpacity(0.0f);
			if (Presentation != EPresentation::Station)
			{
				ULocalPlayer* Player = GetOwningLocalPlayer();
				if (UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr)
				{
					UI->DismissRaidResult();
					return;
				}
			}
			DeactivateWidget();
		}), DismissDuration(), false);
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
			if (Widget->DetailsLeave) Widget->DetailsLeave->SetIsEnabled(false);
			if (!OwnerUI->RequestGameExit(false)) Widget->HandleLeaveFailed(FString());
		}
	};
	LeaveDialog = UI->ShowConfirmDialog(MoveTemp(Args));
}

void UPDRaidResultWidget::HandleLeaveFailed(const FString& Error)
{
	if (!LeaveButton || LeaveButton->GetIsEnabled()) return;
	LeaveButton->SetIsEnabled(true);
	if (DetailsLeave) DetailsLeave->SetIsEnabled(true);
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
