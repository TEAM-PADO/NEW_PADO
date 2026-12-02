// Copyright PADO. All Rights Reserved.

#include "UI/Settings/Widget/PDSettingsScreenWidget.h"
#include "Tutorial/PDTutorialSubsystem.h"

#include "CommonAnimatedSwitcher.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerState.h"
#include "Settings/PDGameUserSettings.h"
#include "Settings/PDKeyBindingSubsystem.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDConfirmDialogWidget.h"
#include "UI/Common/PDTabListWidget.h"
#include "UI/PDUILog.h"
#include "UI/Settings/PDSettingsDesignerPreview.h"
#include "UI/Settings/PDSettingsText.h"
#include "UI/Settings/ViewModel/PDSettingKeyBindingViewModel.h"
#include "UI/Settings/ViewModel/PDSettingsViewModel.h"
#include "UI/Settings/Widget/PDKeyCaptureWidget.h"
#include "UI/Settings/Widget/PDSettingsPanelWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "UI/Save/ViewModel/PDSaveStatusViewModel.h"
#include "UI/PDUISubsystem.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "Engine/World.h"

UPDSettingsScreenWidget::UPDSettingsScreenWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsBackHandler = true;
}

void UPDSettingsScreenWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	SettingsViewModel = NewObject<UPDSettingsViewModel>(this);
	SettingsViewModel->Initialize(UPDGameUserSettings::Get(), LocalPlayer ? LocalPlayer->GetSubsystem<UPDKeyBindingSubsystem>() : nullptr);
	SettingsViewModel->OnKeyCaptureRequested.AddUObject(this, &ThisClass::HandleKeyCaptureRequested);
	SettingsViewModel->OnVideoConfirmationResolved.AddUObject(this, &ThisClass::RefreshButtons);

	TabList_Settings->SetLinkedSwitcher(Switcher_Panels);
	TabList_Settings->OnTabSelected.AddDynamic(this, &ThisClass::HandleTabSelected);

	if (PanelClass)
	{
		for (const EPDSettingsTab Tab : TEnumRange<EPDSettingsTab>())
		{
			UPDSettingsPanelWidget* Panel = CreateWidget<UPDSettingsPanelWidget>(this, PanelClass);
			Panel->SetItems(SettingsViewModel->GetItems(Tab));
			Switcher_Panels->AddChild(Panel);
			Panels.Add(Tab, Panel);
		}
	}
	else
	{
		UE_LOG(LogPDUI, Warning, TEXT("%s has no PanelClass. Assign it in the widget defaults."), *GetNameSafe(GetClass()));
	}

	if (Button_Close)
	{
		Button_Close->OnClicked().AddWeakLambda(this, [this] { RequestBack(); });
	}
	Button_Defaults->OnClicked().AddUObject(this, &ThisClass::HandleDefaultsClicked);
	Button_Cancel->OnClicked().AddWeakLambda(this, [this] { RequestBack(); });
	Button_Apply->OnClicked().AddUObject(this, &ThisClass::HandleApplyClicked);
	if (Button_MainMenu)
	{
		Button_MainMenu->OnClicked().AddWeakLambda(this, [this] { RequestGameExit(false); });
	}
	if (Button_QuitGame)
	{
		Button_QuitGame->OnClicked().AddWeakLambda(this, [this] { RequestGameExit(true); });
	}

	const INotifyFieldValueChanged::FFieldValueChangedDelegate FieldChangedDelegate =
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleViewModelFieldChanged);
	SettingsViewModel->AddFieldValueChangedDelegate(UPDSettingsViewModel::FFieldNotificationClassDescriptor::bHasPendingChanges, FieldChangedDelegate);
	SettingsViewModel->AddFieldValueChangedDelegate(UPDSettingsViewModel::FFieldNotificationClassDescriptor::bIsAvailable, FieldChangedDelegate);
}

void UPDSettingsScreenWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	RefreshGameMenu();
#if WITH_EDITOR
	if (IsDesignTime())
	{
		BuildDesignerPreview();
	}
#endif
}

void UPDSettingsScreenWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 탭 목록은 화면에서 내려갈 때 탭을 모두 지우므로 올라올 때마다 다시 등록한다.
	RegisterTabs();
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->OnGameExitFailed.AddUniqueDynamic(this, &ThisClass::HandleGameExitFailed);
			UI->OnStationExitVoteStarted.AddUniqueDynamic(this, &ThisClass::HandleStationExitVoteStarted);
		}
	}
}

void UPDSettingsScreenWidget::NativeDestruct()
{
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->OnGameExitFailed.RemoveDynamic(this, &ThisClass::HandleGameExitFailed);
			UI->OnStationExitVoteStarted.RemoveDynamic(this, &ThisClass::HandleStationExitVoteStarted);
		}
	}
	bGameExitPending = false;
	// 열린 채로 맵을 옮기는 경우에도 밝기·음량 미리보기가 남지 않게 한다.
	if (SettingsViewModel)
	{
		SettingsViewModel->Revert();
	}

	Super::NativeDestruct();
}

void UPDSettingsScreenWidget::NativeOnActivated()
{
	// 초점 대상이 현재 탭을 따르므로 활성화 처리 전에 값과 탭을 맞춘다.
	SettingsViewModel->ReloadValues();
	RefreshGameMenu();
	TabList_Settings->SelectTabByID(GetTabId(EPDSettingsTab::General), true);
	RefreshButtons();

	Super::NativeOnActivated();
}

void UPDSettingsScreenWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	RefreshSaveActions();
}

void UPDSettingsScreenWidget::NativeOnDeactivated()
{
	if (SettingsViewModel) SettingsViewModel->ResolveVideoConfirmation(false);
	Super::NativeOnDeactivated();
}

bool UPDSettingsScreenWidget::HandleScreenBackAction()
{
	RequestClose();
	return true;
}

UPDActivatableWidget* UPDSettingsScreenWidget::GetLocalBackTarget() const
{
	return Stack_Dialogs ? Cast<UPDActivatableWidget>(Stack_Dialogs->GetActiveWidget()) : nullptr;
}

FReply UPDSettingsScreenWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::R && !InKeyEvent.IsControlDown() && !InKeyEvent.IsAltDown()
		&& !HasTextInputFocus()
		&& Button_Defaults->GetIsEnabled() && (!Stack_Dialogs || !Stack_Dialogs->GetActiveWidget()))
	{
		HandleDefaultsClicked();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

UWidget* UPDSettingsScreenWidget::NativeGetDesiredFocusTarget() const
{
	if (const TObjectPtr<UPDSettingsPanelWidget>* Panel = Panels.Find(GetActiveTab()))
	{
		if (UWidget* FocusTarget = (*Panel)->GetFirstFocusTarget())
		{
			return FocusTarget;
		}
	}

	return Button_Cancel;
}

void UPDSettingsScreenWidget::RegisterTabs()
{
	if (TabList_Settings->GetTabCount() > 0)
	{
		return;
	}

	for (const EPDSettingsTab Tab : TEnumRange<EPDSettingsTab>())
	{
		const TObjectPtr<UPDSettingsPanelWidget>* Panel = Panels.Find(Tab);
		TabList_Settings->AddTab(GetTabId(Tab), PDSettingsText::Get(GetTabLabelKey(Tab)), Panel ? Panel->Get() : nullptr);
	}
}

#if WITH_EDITOR
void UPDSettingsScreenWidget::BuildDesignerPreview()
{
	if (!DesignerPreviewViewModel)
	{
		DesignerPreviewViewModel = PDSettingsDesignerPreview::CreateViewModel(this);
	}

	TArray<FText> TabLabels;
	int32 PreviewTabIndex = 0;
	for (const EPDSettingsTab Tab : TEnumRange<EPDSettingsTab>())
	{
		if (Tab == DesignerPreviewTab)
		{
			PreviewTabIndex = TabLabels.Num();
		}
		TabLabels.Add(PDSettingsText::Get(GetTabLabelKey(Tab)));
	}
	TabList_Settings->ShowDesignerPreview(TabLabels, PreviewTabIndex);

	// 디자이너에서는 미리 볼 탭의 패널 하나만 만든다.
	Switcher_Panels->ClearChildren();
	if (PanelClass)
	{
		UPDSettingsPanelWidget* Panel = CreateWidget<UPDSettingsPanelWidget>(this, PanelClass);
		Panel->SetItems(DesignerPreviewViewModel->GetItems(DesignerPreviewTab));
		Switcher_Panels->AddChild(Panel);
	}
}
#endif

void UPDSettingsScreenWidget::HandleApplyClicked()
{
	SettingsViewModel->Apply();
	if (SettingsViewModel->IsVideoConfirmationPending())
	{
		if (!ConfirmDialogClass || !Stack_Dialogs)
		{
			SettingsViewModel->ResolveVideoConfirmation(false);
			return;
		}
		FPDConfirmDialogArgs Args;
		Args.Title = PDSettingsText::Get(TEXT("VideoConfirm.Title"));
		Args.Body = PDSettingsText::Get(TEXT("VideoConfirm.Body"));
		Args.ConfirmText = PDSettingsText::Get(TEXT("VideoConfirm.Keep"));
		Args.CancelText = PDSettingsText::Get(TEXT("VideoConfirm.Revert"));
		Args.TimeoutFormat = PDSettingsText::Get(TEXT("VideoConfirm.Countdown"));
		Args.TimeoutSeconds = 15;
		Args.OnClosed = [Model = TWeakObjectPtr<UPDSettingsViewModel>(SettingsViewModel)](EPDConfirmDialogResult Result)
		{
			if (Model.IsValid()) Model->ResolveVideoConfirmation(Result == EPDConfirmDialogResult::Confirmed);
		};
		ShowConfirmDialog(MoveTemp(Args));
	}
	RefreshButtons();
}

void UPDSettingsScreenWidget::HandleDefaultsClicked()
{
	SettingsViewModel->ResetTabToDefaults(GetActiveTab());
}

void UPDSettingsScreenWidget::HandleViewModelFieldChanged(UObject* ViewModel, UE::FieldNotification::FFieldId FieldId)
{
	RefreshButtons();
}

void UPDSettingsScreenWidget::RefreshButtons()
{
	Button_Apply->SetVisibility(SettingsViewModel->HasPendingChanges() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	Button_Apply->SetIsEnabled(!bGameExitPending && !SettingsViewModel->IsVideoConfirmationPending() && SettingsViewModel->HasPendingChanges());
	Button_Defaults->SetIsEnabled(!bGameExitPending && (SettingsViewModel->IsAvailable() || GetActiveTab() == EPDSettingsTab::KeyBindings));
	Button_Cancel->SetIsEnabled(!bGameExitPending);
	if (Button_Close) Button_Close->SetIsEnabled(!bGameExitPending);
	if (Button_MainMenu) Button_MainMenu->SetIsEnabled(!bGameExitPending);
	if (Button_QuitGame) Button_QuitGame->SetIsEnabled(!bGameExitPending);
}

void UPDSettingsScreenWidget::RequestClose()
{
	if (bGameExitPending) return;
	if (!SettingsViewModel->HasPendingChanges())
	{
		CloseScreen();
		return;
	}

	using namespace PDSettingsText::Key;
	FPDConfirmDialogArgs Args;
	Args.Title = PDSettingsText::Get(DialogUnsavedTitle);
	Args.Body = PDSettingsText::Get(DialogUnsavedBody);
	Args.ConfirmText = PDSettingsText::Get(DialogUnsavedConfirm);
	Args.CancelText = PDSettingsText::Get(DialogUnsavedCancel);
	Args.OnClosed = [WeakThis = TWeakObjectPtr<ThisClass>(this)](const EPDConfirmDialogResult Result)
	{
		if (ThisClass* Screen = WeakThis.Get(); Screen && Result == EPDConfirmDialogResult::Confirmed)
		{
			Screen->CloseScreen();
		}
	};
	ShowConfirmDialog(MoveTemp(Args));
}

void UPDSettingsScreenWidget::CloseScreen()
{
	SettingsViewModel->Revert();
	DeactivateWidget();
}

void UPDSettingsScreenWidget::RefreshGameMenu()
{
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	const UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	const bool bGameMenu = !IsDesignTime() && UI && UI->IsGameplayWorld();
	if (HBox_GameActions)
	{
		HBox_GameActions->SetVisibility(bGameMenu ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (Button_MainMenu)
	{
		// 정거장에서 나가면 메인 메뉴로 돌아간다. 방장은 혼자 나가지 않고 종료 투표를 연다.
		const UPDStationViewModel* Station = bGameMenu && UI->IsInStation() ? UI->FindStationViewModel() : nullptr;
		// 튜토리얼 맵에서는 메인 메뉴로 가기 대신 튜토리얼을 건너뛴다(완료로 기록하고 메뉴로 간다).
		if (bGameMenu && UPDTutorialSubsystem::IsTutorialWorld(this))
		{
			Button_MainMenu->SetButtonText(PDSettingsText::GetOrFallback(TEXT("GameMenu.SkipTutorial"), NSLOCTEXT("PADO.Tutorial", "SkipTutorial", "튜토리얼 건너뛰기")));
		}
		else
		{
			Button_MainMenu->SetButtonText(PDSettingsText::Get(bGameMenu && UI->IsInRaid() ? TEXT("GameMenu.LeaveRaid")
				: !bGameMenu || !UI->IsInStation() ? TEXT("GameMenu.MainMenu")
				: Station && Station->IsLocalHost() ? TEXT("GameMenu.StartStationVote") : TEXT("GameMenu.LeaveStation")));
		}
	}
	if (Button_QuitGame)
	{
		// 프로그램 종료는 메인 메뉴에서 한다. 게임 중에는 기존 나가기·종료 투표만 제공한다.
		Button_QuitGame->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (auto* Hint = Cast<UCommonTextBlock>(WidgetTree->FindWidget(TEXT("Text_BackHint"))))
	{
		Hint->SetText(PDSettingsText::Get(bGameMenu ? TEXT("GameMenu.Resume") : TEXT("Input.Back")));
	}
	RefreshSaveActions();
}

void UPDSettingsScreenWidget::RequestGameExit(bool bQuitApplication)
{
	ULocalPlayer* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (!UI || !UI->IsGameplayWorld() || !ConfirmDialogClass || bGameExitPending || Stack_Dialogs->GetActiveWidget())
	{
		return;
	}
	if (!bQuitApplication && UPDTutorialSubsystem::IsTutorialWorld(this))
	{
		RequestSkipTutorial();
		return;
	}
	const bool bInStation = UI->IsInStation();
	// 정거장 뷰모델은 정거장 HUD가 만들지만, 나가기 판단에 꼭 필요하므로 없으면 여기서 만든다.
	const UPDStationViewModel* Station = bInStation ? UI->FindOrCreateViewModel<UPDStationViewModel>() : nullptr;
	const bool bCanExit = UI->CanRequestGameExit(bQuitApplication);
	FPDConfirmDialogArgs Args;
	const bool bInRaid = UI->IsInRaid();
	Args.Title = PDSettingsText::Get(bQuitApplication ? TEXT("GameMenu.Quit")
		: bInRaid ? TEXT("GameMenu.LeaveRaid")
		: Station && Station->IsLocalHost() ? TEXT("GameMenu.StartStationVote")
		: bInStation ? TEXT("GameMenu.LeaveStation") : TEXT("GameMenu.MainMenu"));
	Args.Body = PDSettingsText::Get(!bCanExit ? TEXT("GameMenu.ExitUnavailable") :
		(SettingsViewModel->HasPendingChanges() ? TEXT("GameMenu.ExitUnsaved") : TEXT("GameMenu.ExitConfirm")));
	if (Station)
	{
		Args.Body = PDSettingsText::Get(GetStationExitBodyKey(*Station, bQuitApplication, bCanExit));
		if (bCanExit && SettingsViewModel->HasPendingChanges())
		{
			Args.Body = FText::Format(PDSettingsText::Get(TEXT("GameMenu.ExitWithUnsaved")), Args.Body);
		}
	}
	else if (bInRaid)
	{
		Args.Body = PDSettingsText::Get(GetRaidExitBodyKey(bQuitApplication, bCanExit));
		// 방장이 나가면 서버가 레이드 전체를 끝낸다. 남은 참가자의 손실을 함께 알린다.
		if (bCanExit && GetWorld()->GetNetMode() != NM_Client)
		{
			Args.Body = FText::Format(PDSettingsText::Get(TEXT("GameMenu.LeaveRaidHostWarning")), Args.Body);
		}
		if (bCanExit && SettingsViewModel->HasPendingChanges())
		{
			Args.Body = FText::Format(PDSettingsText::Get(TEXT("GameMenu.ExitWithUnsaved")), Args.Body);
		}
	}
	else if (bCanExit && UI->UsesPrototypeExit())
	{
		Args.Body = PDSettingsText::Get(TEXT("GameMenu.ExitPrototypeConfirm"));
		if (SettingsViewModel->HasPendingChanges())
		{
			Args.Body = FText::Format(PDSettingsText::Get(TEXT("GameMenu.ExitWithUnsaved")), Args.Body);
		}
		if (GetWorld()->GetNetMode() == NM_ListenServer)
		{
			Args.Body = FText::Format(PDSettingsText::Get(TEXT("GameMenu.ExitHostWarning")), Args.Body);
		}
	}
	if (bCanExit)
	{
		Args.Body = WithSaveWarning(Args.Body);
	}
	Args.ConfirmText = PDSettingsText::Get(bCanExit ? TEXT("GameMenu.ExitProceed") : TEXT("GameMenu.Close"));
	// 나갈 수 없을 때는 안내만 하므로 닫기 하나만 둔다.
	Args.CancelText = bCanExit ? PDSettingsText::Get(PDSettingsText::Key::DialogCancel) : FText::GetEmpty();
	Args.OnClosed = [WeakThis = TWeakObjectPtr<ThisClass>(this), bQuitApplication, bCanExit](EPDConfirmDialogResult Result)
	{
		ThisClass* Screen = WeakThis.Get();
		if (!Screen || !bCanExit || Result != EPDConfirmDialogResult::Confirmed)
		{
			return;
		}
		ULocalPlayer* Owner = Screen->GetOwningLocalPlayer();
		UPDUISubsystem* OwnerUI = Owner ? Owner->GetSubsystem<UPDUISubsystem>() : nullptr;
		if (OwnerUI && OwnerUI->CanRequestGameExit(bQuitApplication))
		{
			Screen->bGameExitPending = true;
			Screen->RefreshButtons();
			Screen->SettingsViewModel->Revert();
			if (!OwnerUI->RequestGameExit(bQuitApplication)) Screen->HandleGameExitFailed(FString());
		}
	};
	ShowConfirmDialog(MoveTemp(Args));
}

void UPDSettingsScreenWidget::RequestSkipTutorial()
{
	// 튜토리얼은 프로필·세션을 쓰지 않으므로 저장 경고 없이 확인만 받는다.
	FPDConfirmDialogArgs Args;
	Args.Title = PDSettingsText::GetOrFallback(TEXT("GameMenu.SkipTutorial"), NSLOCTEXT("PADO.Tutorial", "SkipTutorial", "튜토리얼 건너뛰기"));
	Args.Body = PDSettingsText::GetOrFallback(TEXT("GameMenu.SkipTutorialConfirm"),
		NSLOCTEXT("PADO.Tutorial", "SkipTutorialConfirm", "튜토리얼을 건너뛰고 메인 메뉴로 갑니다. 튜토리얼은 다시 자동으로 열리지 않습니다."));
	Args.ConfirmText = PDSettingsText::GetOrFallback(TEXT("GameMenu.SkipTutorialProceed"), NSLOCTEXT("PADO.Tutorial", "SkipTutorialProceed", "건너뛰기"));
	Args.CancelText = PDSettingsText::Get(PDSettingsText::Key::DialogCancel);
	Args.OnClosed = [WeakThis = TWeakObjectPtr<ThisClass>(this)](EPDConfirmDialogResult Result)
	{
		ThisClass* Screen = WeakThis.Get();
		if (!Screen || Result != EPDConfirmDialogResult::Confirmed) return;
		Screen->bGameExitPending = true;
		Screen->RefreshButtons();
		Screen->SettingsViewModel->Revert();
		UPDTutorialSubsystem::CompleteTutorialAndReturnToMenu(Screen);
	};
	ShowConfirmDialog(MoveTemp(Args));
}

void UPDSettingsScreenWidget::RefreshSaveActions()
{
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	const UPDSaveStatusViewModel* Save = !IsDesignTime() && UI && UI->IsGameplayWorld() ? UI->FindOrCreateViewModel<UPDSaveStatusViewModel>() : nullptr;
	// 출격 시작 저장은 로딩 화면의 재시도를 쓰므로 레이드 중에는 개인 재저장을 보여 주지 않는다.
	if (!Save || !Save->CanRetrySave() || UI->IsInRaid())
	{
		if (Button_RetrySave) Button_RetrySave->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	if (!Button_RetrySave && HBox_GameActions && Button_QuitGame)
	{
		// 기존 게임 버튼과 같은 모양을 쓰도록 같은 클래스로 만든다.
		Button_RetrySave = CreateWidget<UPDButtonBase>(this, Button_QuitGame->GetClass());
		Button_RetrySave->SetButtonText(PDSettingsText::Get(TEXT("GameMenu.RetrySave")));
		Button_RetrySave->OnClicked().AddUObject(this, &ThisClass::HandleRetrySaveClicked);
		UHorizontalBoxSlot* NewSlot = HBox_GameActions->AddChildToHorizontalBox(Button_RetrySave);
		if (const UHorizontalBoxSlot* QuitSlot = Cast<UHorizontalBoxSlot>(Button_QuitGame->Slot))
		{
			NewSlot->SetPadding(QuitSlot->GetPadding());
			NewSlot->SetSize(QuitSlot->GetSize());
			NewSlot->SetHorizontalAlignment(QuitSlot->GetHorizontalAlignment());
			NewSlot->SetVerticalAlignment(QuitSlot->GetVerticalAlignment());
		}
	}
	if (Button_RetrySave)
	{
		Button_RetrySave->SetVisibility(ESlateVisibility::Visible);
		Button_RetrySave->SetIsEnabled(!bGameExitPending);
	}
}

void UPDSettingsScreenWidget::HandleRetrySaveClicked()
{
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (UPDSaveStatusViewModel* Save = UI ? UI->FindOrCreateViewModel<UPDSaveStatusViewModel>() : nullptr)
	{
		Save->RequestRetrySave();
	}
	RefreshSaveActions();
}

FText UPDSettingsScreenWidget::WithSaveWarning(FText Body) const
{
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	const UPDSaveStatusViewModel* Save = UI ? UI->FindOrCreateViewModel<UPDSaveStatusViewModel>() : nullptr;
	return Save && Save->IsSaveAtRisk() ? FText::Format(PDSettingsText::Get(TEXT("GameMenu.ExitWhileSaving")), Body) : Body;
}

const TCHAR* UPDSettingsScreenWidget::GetStationExitBodyKey(const UPDStationViewModel& Station, const bool bQuitApplication, const bool bCanExit)
{
	if (bQuitApplication)
	{
		return TEXT("GameMenu.QuitInStation");
	}
	if (bCanExit)
	{
		return Station.IsLocalHost() ? TEXT("GameMenu.StartStationVoteConfirm") : TEXT("GameMenu.LeaveStationConfirm");
	}
	if (Station.IsLocalLeaving())
	{
		return TEXT("GameMenu.LeavingStation");
	}
	if (Station.IsLocalHost() && Station.GetPhase() == EPDStationPhase::StationOpen)
	{
		// 방장이 나갈 수 없는 정거장 상태는 투표 진행 중이거나 취소·부결 직후의 재요청 대기다.
		if (Station.IsExitVoteActive()) return TEXT("GameMenu.StationVoteInProgress");
		if (Station.GetExitVoteRetrySeconds() > 0.f) return TEXT("GameMenu.StationVoteRetry");
	}
	return TEXT("GameMenu.StationExitUnavailable");
}

const TCHAR* UPDSettingsScreenWidget::GetRaidExitBodyKey(const bool bQuitApplication, const bool bCanExit) const
{
	if (bQuitApplication)
	{
		return TEXT("GameMenu.QuitInRaid");
	}
	if (!bCanExit)
	{
		return TEXT("GameMenu.RaidExitUnavailable");
	}
	// 손실 여부는 서버가 확정한 내 레이드 결과로 안내한다. 시작 전에는 손실이 없다.
	const APDRaidGameState* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	const APlayerController* Owner = GetOwningPlayer();
	const FPDRaidParticipant* Self = Raid && Owner && Owner->PlayerState ? Raid->FindRaidParticipant(Owner->PlayerState) : nullptr;
	if (Raid && !Raid->HasMatchStarted())
	{
		return TEXT("GameMenu.LeaveRaidLoading");
	}
	if (Self && Self->State == EPDRaidParticipantState::Extracted)
	{
		return TEXT("GameMenu.LeaveRaidExtracted");
	}
	if (Self && Self->State == EPDRaidParticipantState::Failed)
	{
		return TEXT("GameMenu.LeaveRaidFailed");
	}
	return TEXT("GameMenu.LeaveRaidConfirm");
}

void UPDSettingsScreenWidget::HandleStationExitVoteStarted()
{
	// 방장의 나가기는 종료 투표로 시작됐다. 이동을 기다리지 않고 메뉴를 닫아 자동으로 열린 투표 창이 보이게 한다.
	if (!bGameExitPending) return;
	bGameExitPending = false;
	RefreshButtons();
	DeactivateWidget();
}

void UPDSettingsScreenWidget::HandleGameExitFailed(const FString& Error)
{
	if (!bGameExitPending) return;
	bGameExitPending = false;
	RefreshButtons();
	FPDConfirmDialogArgs Args;
	Args.Title = PDSettingsText::Get(TEXT("GameMenu.ExitFailedTitle"));
	// 나가기를 처리한 쪽이 화면 문구로 바꾼 사유를 주면 그대로 보여 준다.
	Args.Body = Error.IsEmpty() ? PDSettingsText::Get(TEXT("GameMenu.ExitFailedBody")) : FText::FromString(Error);
	Args.ConfirmText = PDSettingsText::Get(TEXT("GameMenu.Close"));
	ShowConfirmDialog(MoveTemp(Args));
}

void UPDSettingsScreenWidget::ShowConfirmDialog(FPDConfirmDialogArgs Args)
{
	if (!ConfirmDialogClass)
	{
		UE_LOG(LogPDUI, Warning, TEXT("%s has no ConfirmDialogClass. The dialog was skipped and treated as confirmed."), *GetNameSafe(GetClass()));
		if (Args.OnClosed)
		{
			Args.OnClosed(EPDConfirmDialogResult::Confirmed);
		}
		return;
	}

	Stack_Dialogs->AddWidget<UPDConfirmDialogWidget>(ConfirmDialogClass, [&Args](UPDConfirmDialogWidget& Dialog)
	{
		Dialog.Setup(MoveTemp(Args));
	});
}

void UPDSettingsScreenWidget::HandleKeyCaptureRequested(UPDSettingKeyBindingViewModel* Item)
{
	if (!Item)
	{
		return;
	}

	if (!KeyCaptureClass)
	{
		UE_LOG(LogPDUI, Warning, TEXT("%s has no KeyCaptureClass. Assign it in the widget defaults."), *GetNameSafe(GetClass()));
		return;
	}

	const FName MappingName = Item->GetMappingName();
	const FText ActionName = Item->GetDisplayName();
	Stack_Dialogs->AddWidget<UPDKeyCaptureWidget>(KeyCaptureClass, [this, MappingName, &ActionName](UPDKeyCaptureWidget& KeyCapture)
	{
		KeyCapture.Setup(ActionName, [WeakThis = TWeakObjectPtr<ThisClass>(this), MappingName](const FKey& Key)
		{
			if (ThisClass* Screen = WeakThis.Get())
			{
				Screen->HandleKeyCaptured(MappingName, Key);
			}
		});
	});
}

void UPDSettingsScreenWidget::HandleKeyCaptured(const FName MappingName, const FKey& Key)
{
	const FName ConflictMappingName = SettingsViewModel->FindKeyConflict(MappingName, Key);
	if (ConflictMappingName.IsNone())
	{
		SettingsViewModel->AssignKey(MappingName, Key);
		return;
	}

	using namespace PDSettingsText::Key;
	FFormatNamedArguments BodyArgs;
	BodyArgs.Add(PDSettingsText::Arg::KeyName, Key.GetDisplayName(false));
	BodyArgs.Add(PDSettingsText::Arg::Action, SettingsViewModel->GetKeyBindingDisplayName(ConflictMappingName));

	FPDConfirmDialogArgs Args;
	Args.Title = PDSettingsText::Get(KeyBindingsConflictTitle);
	Args.Body = FText::Format(PDSettingsText::Get(KeyBindingsConflictBody), BodyArgs);
	Args.ConfirmText = PDSettingsText::Get(KeyBindingsConflictConfirm);
	Args.CancelText = PDSettingsText::Get(DialogCancel);
	Args.OnClosed = [WeakThis = TWeakObjectPtr<ThisClass>(this), MappingName, Key](const EPDConfirmDialogResult Result)
	{
		if (ThisClass* Screen = WeakThis.Get(); Screen && Result == EPDConfirmDialogResult::Confirmed)
		{
			Screen->SettingsViewModel->AssignKey(MappingName, Key);
		}
	};
	ShowConfirmDialog(MoveTemp(Args));
}

EPDSettingsTab UPDSettingsScreenWidget::GetActiveTab() const
{
	const FName ActiveTabId = TabList_Settings->GetActiveTab();
	for (const EPDSettingsTab Tab : TEnumRange<EPDSettingsTab>())
	{
		if (GetTabId(Tab) == ActiveTabId)
		{
			return Tab;
		}
	}

	return EPDSettingsTab::General;
}

void UPDSettingsScreenWidget::HandleTabSelected(FName TabId)
{
	RefreshButtons();

	// 탭을 넘기면 숨겨진 패널에 초점이 남지 않도록 새 패널의 첫 줄로 옮긴다.
	if (IsActivated())
	{
		RequestRefreshFocus();
	}
}

FName UPDSettingsScreenWidget::GetTabId(const EPDSettingsTab Tab)
{
	return FName(StaticEnum<EPDSettingsTab>()->GetNameStringByValue(static_cast<int64>(Tab)));
}

const TCHAR* UPDSettingsScreenWidget::GetTabLabelKey(const EPDSettingsTab Tab)
{
	using namespace PDSettingsText::Key;
	switch (Tab)
	{
	case EPDSettingsTab::General:
		return TabGeneral;

	case EPDSettingsTab::Display:
		return TabDisplay;

	case EPDSettingsTab::Audio:
		return TabAudio;

	case EPDSettingsTab::Controls:
		return TabControls;

	case EPDSettingsTab::KeyBindings:
		return TabKeyBindings;

	case EPDSettingsTab::Accessibility:
		return TabAccessibility;
	}

	return TabGeneral;
}
