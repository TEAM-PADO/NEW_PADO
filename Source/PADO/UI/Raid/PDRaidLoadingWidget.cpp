// Copyright PADO. All Rights Reserved.

#include "UI/Raid/PDRaidLoadingWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Character/PDPlayerController.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/VerticalBox.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUILog.h"
#include "UI/PDUISubsystem.h"
#include "UI/Station/PDStationWidgetHelpers.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"

namespace PDRaidLoadingWidget
{
	constexpr float RetryInterval = 0.25f;
	constexpr int32 MaxRetries = 40;
	/** 저장 대기 표시는 변경 알림이 늦을 수 있어 이 주기(초)로 다시 읽는다. */
	constexpr float StatusRefreshInterval = 0.25f;
	/** APDPlayerController가 출격 기록 저장 실패를 알릴 때 쓰는 요청 이름이다. */
	const FName RaidStartSaveRequest(TEXT("RaidStartSave"));
}

UPDRaidLoadingWidget::UPDRaidLoadingWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputMode = EPDUIInputMode::Game;
}

TSharedRef<SWidget> UPDRaidLoadingWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		const UPDUITheme& Theme = *UPDUITheme::Resolve(this);
		UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>();
		WidgetTree->RootWidget = Root;

		UBorder* Window = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_Window"));
		Window->SetPadding(Theme.PanelPadding);
		UOverlaySlot* WindowSlot = Root->AddChildToOverlay(Window);
		WindowSlot->SetHorizontalAlignment(HAlign_Center);
		WindowSlot->SetVerticalAlignment(VAlign_Center);

		UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>();
		Window->AddChild(Body);
		PDStationUI::AddText(*WidgetTree, *Body, Theme, UPDStationViewModel::Text(TEXT("Raid.Loading.Title")), TEXT("Text_Title"), true);
		StatusText = PDStationUI::AddText(*WidgetTree, *Body, Theme, UPDStationViewModel::Text(TEXT("Raid.Loading.Waiting")), TEXT("Text_Status"));
		PDStationUI::AddText(*WidgetTree, *Body, Theme, UPDStationViewModel::Text(TEXT("Raid.Loading.Hint")), TEXT("Text_Hint"), false, true);
	}
	return Super::RebuildWidget();
}

void UPDRaidLoadingWidget::NativeConstruct()
{
	Super::NativeConstruct();
	RetryCount = 0;
	bStartSaveFailed = false;
	if (APDPlayerController* Controller = Cast<APDPlayerController>(GetOwningPlayer()))
	{
		BoundController = Controller;
		Controller->OnStationRequestResult.AddUniqueDynamic(this, &ThisClass::HandleRequestResult);
	}
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->OnGameExitFailed.AddUniqueDynamic(this, &ThisClass::HandleGameExitFailed);
		}
	}
	BindToRaidState();
}

void UPDRaidLoadingWidget::NativeDestruct()
{
	if (APDRaidGameState* State = RaidState.Get())
	{
		State->OnRaidStateChanged.RemoveDynamic(this, &ThisClass::HandleRaidStateChanged);
	}
	if (APDPlayerController* Controller = BoundController.Get())
	{
		Controller->OnStationRequestResult.RemoveDynamic(this, &ThisClass::HandleRequestResult);
	}
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->OnGameExitFailed.RemoveDynamic(this, &ThisClass::HandleGameExitFailed);
		}
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RetryHandle);
	}
	RaidState.Reset();
	BoundController.Reset();
	Super::NativeDestruct();
}

void UPDRaidLoadingWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	StatusRefreshRemaining -= InDeltaTime;
	if (StatusRefreshRemaining <= 0.f)
	{
		StatusRefreshRemaining = PDRaidLoadingWidget::StatusRefreshInterval;
		RefreshStatus();
	}
}

void UPDRaidLoadingWidget::BindToRaidState()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (APDRaidGameState* State = World->GetGameState<APDRaidGameState>())
	{
		RaidState = State;
		State->OnRaidStateChanged.AddUniqueDynamic(this, &ThisClass::HandleRaidStateChanged);
		HandleRaidStateChanged();
		return;
	}

	// GameState가 아직 복제되지 않았으면 잠시 다시 찾는다. 레이드가 아닌 맵이면 닫는다.
	if (World->GetGameState() == nullptr && RetryCount++ < PDRaidLoadingWidget::MaxRetries)
	{
		World->GetTimerManager().SetTimer(RetryHandle, FTimerDelegate::CreateUObject(this, &ThisClass::BindToRaidState),
			PDRaidLoadingWidget::RetryInterval, false);
		return;
	}
	DeactivateWidget();
}

void UPDRaidLoadingWidget::HandleRaidStateChanged()
{
	const APDRaidGameState* State = RaidState.Get();
	if (State && State->HasMatchStarted() && IsActivated())
	{
		DeactivateWidget();
		return;
	}
	RefreshStatus();
}

void UPDRaidLoadingWidget::RefreshStatus()
{
	if (!StatusText)
	{
		return;
	}
	// 전원 로딩 뒤에는 서버가 출격 기록을 파일에 저장하고 성공을 확인한 다음에 레이드를 시작한다.
	const APDRaidGameState* State = RaidState.Get();
	const TCHAR* Key = bStartSaveFailed ? TEXT("Raid.Loading.SaveFailed")
		: State && State->IsRaidStartPending() ? TEXT("Raid.Loading.Saving")
		: TEXT("Raid.Loading.Waiting");
	StatusText->SetText(UPDStationViewModel::Text(Key));
}

void UPDRaidLoadingWidget::HandleRequestResult(const FName Request, const bool bSuccess, const FString& Reason)
{
	if (Request != PDRaidLoadingWidget::RaidStartSaveRequest || bSuccess)
	{
		return;
	}
	UE_LOG(LogPDUI, Log, TEXT("Raid start save failed: %s"), *Reason);
	bStartSaveFailed = true;
	RefreshStatus();
	ShowSaveFailedDialog();
}

void UPDRaidLoadingWidget::ShowSaveFailedDialog()
{
	ULocalPlayer* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (!UI)
	{
		return;
	}
	// 뒤로가기와 처음 초점은 취소 쪽이므로, 안전한 "다시 저장"을 취소 버튼(오른쪽)에 둔다. 나가기는 확인 버튼(왼쪽)이다.
	FPDConfirmDialogArgs Args;
	Args.Title = UPDStationViewModel::Text(TEXT("Raid.Loading.SaveFailedTitle"));
	Args.Body = UPDStationViewModel::Text(TEXT("Raid.Loading.SaveFailedBody"));
	Args.ConfirmText = UPDStationViewModel::Text(TEXT("Raid.Loading.Leave"));
	Args.CancelText = UPDStationViewModel::Text(TEXT("Raid.Loading.RetrySave"));
	Args.OnClosed = [WeakThis = TWeakObjectPtr<ThisClass>(this)](const EPDConfirmDialogResult Result)
	{
		ThisClass* Screen = WeakThis.Get();
		if (!Screen)
		{
			return;
		}
		ULocalPlayer* Owner = Screen->GetOwningLocalPlayer();
		UPDUISubsystem* OwnerUI = Owner ? Owner->GetSubsystem<UPDUISubsystem>() : nullptr;
		Screen->bStartSaveFailed = false;
		if (Result == EPDConfirmDialogResult::Confirmed)
		{
			// 레이드 시작 전 나가기다. 결과는 서버가 정하고 개인 거점으로 보낸다. 거절되면 HandleGameExitFailed가 다시 묻는다.
			if (!OwnerUI || !OwnerUI->RequestGameExit(false))
			{
				Screen->HandleGameExitFailed(FString());
			}
		}
		else if (APDPlayerController* Controller = Screen->BoundController.Get())
		{
			// 같은 결과 ID로 저장 결과를 다시 보낸다. 또 실패하면 서버가 다시 알린다.
			Controller->RequestRetryProfileCheckpoint();
		}
		Screen->RefreshStatus();
	};
	UI->ShowConfirmDialog(MoveTemp(Args));
}

void UPDRaidLoadingWidget::HandleGameExitFailed(const FString& Error)
{
	// 시작 보류 중에 나가기가 거절되면 다시 고를 수 있게 같은 확인창을 띄운다.
	const APDRaidGameState* State = RaidState.Get();
	if (IsActivated() && State && !State->HasMatchStarted())
	{
		UE_LOG(LogPDUI, Log, TEXT("Raid leave during start hold failed: %s"), *Error);
		bStartSaveFailed = true;
		RefreshStatus();
		ShowSaveFailedDialog();
	}
}
