#include "UI/PDUISubsystem.h"

#include "Blueprint/UserWidget.h"
#include "Character/PDPlayerController.h"
#include "CommonActivatableWidget.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "UI/Common/PDConfirmDialogWidget.h"
#include "UI/Common/PDUIAudio.h"
#include "UI/Ending/PDEndingWidget.h"
#include "UI/Loading/PDLoadingScreenSubsystem.h"
#include "UI/Raid/PDRaidResultWidget.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "InputMappingContext.h"
#include "Misc/PackageName.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/PDUILog.h"
#include "UI/PDUISettings.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "Tutorial/PDTutorialSubsystem.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Engine/GameViewportClient.h"
#include "UnrealClient.h"
#include "Widgets/SViewport.h"
#include "Slate/SGameLayerManager.h"
#include "Layout/WidgetPath.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Input/CommonUIActionRouterBase.h"
#include "UI/PDActivatableWidget.h"
#include "Engine/GameInstance.h"
#include "TimerManager.h"
#include "Core/Raid/PDRaidGameState.h"
#include "GameFramework/GameStateBase.h"
#include "Core/Station/PDStationGameState.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "UI/Raid/PDRaidLoadingWidget.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/Save/PDSaveStatusWidget.h"
#include "NPC/PDServiceNPC.h"
#include "EngineUtils.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Raid/PDRaidHUDWidget.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"
#include "UI/Station/PDStationHUDWidget.h"
#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	/**
	 * 촬영용으로 게임 뷰포트 위의 UI 전체(모든 UMG 레이어·툴팁·디버그 캔버스)를 숨기거나 되살린다.
	 * 3D 장면은 SViewport가 직접 그리므로 그대로 남고, 숨긴 동안 새로 뜨는 위젯도 이 레이어 안에 있어 같이 숨는다.
	 * 월드 공간 위젯 컴포넌트는 3D로 그려지므로 대상이 아니다. 숨긴 뒤의 상태(true=숨김)를 돌려준다.
	 */
	bool ToggleCaptureUIHidden(UGameViewportClient* ViewportClient)
	{
		if (!ViewportClient)
		{
			return false;
		}
		const TSharedPtr<SGameLayerManager> Layers = StaticCastSharedPtr<SGameLayerManager>(ViewportClient->GetGameLayerManager());
		if (!Layers.IsValid())
		{
			return false;
		}
		const bool bHide = Layers->GetVisibility() != EVisibility::Hidden;
		Layers->SetVisibility(bHide ? EVisibility::Hidden : EVisibility::Visible);
		UE_LOG(LogPDUI, Log, TEXT("Capture UI %s."), bHide ? TEXT("hidden") : TEXT("shown"));
		return bHide;
	}

	FAutoConsoleCommandWithWorld GPDToggleCaptureUICommand(
		TEXT("PD.UI.ToggleHide"),
		TEXT("촬영용: 화면의 UI 전체를 숨기거나 다시 보인다. 게임 안에서는 F10과 같다."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			ToggleCaptureUIHidden(World ? World->GetGameViewport() : nullptr);
		}));

	class FPDGameMenuInputProcessor : public IInputProcessor
	{
	public:
		explicit FPDGameMenuInputProcessor(UPDUISubsystem* InUI) : UI(InUI) {}
		virtual void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override
		{
			UPDUISubsystem* Owner = UI.Get();
			const ULocalPlayer* Player = Owner ? Owner->GetLocalPlayer() : nullptr;
			if (!Player) return;
			Owner->TickRaidHUDKeyHold(Player->ViewportClient && Player->ViewportClient->Viewport &&
				Player->ViewportClient->Viewport->HasFocus());
		}
		/**
		 * 최종 보스 엔딩 화면이 떠 있으면 이 플레이어의 키·마우스·게임패드 버튼(ESC 포함, 콘솔 키 제외)을 모두 건너뛰기 입력으로 보낸다.
		 * 엔딩 위젯이 포커스를 가지면 뷰포트 자체는 포커스가 아니므로, 뷰포트 아래에 포커스가 있는지로 판단한다.
		 */
		UPDEndingWidget* FindEndingTarget(const FInputEvent& Event) const
		{
			UPDUISubsystem* Owner = UI.Get();
			UPDEndingWidget* Ending = Owner ? Owner->GetActiveRaidEnding() : nullptr;
			if (!Ending || !Ending->IsActivated()) return nullptr;
			const ULocalPlayer* Player = Owner->GetLocalPlayer();
			if (!Player || Event.GetUserIndex() != Player->GetControllerId() || !Player->ViewportClient) return nullptr;
			const TSharedPtr<SViewport> Viewport = Player->ViewportClient->GetGameViewportWidget();
			if (!Viewport.IsValid()) return nullptr;
			const FSlateApplication& App = FSlateApplication::Get();
			const bool bFocused = App.GetUserFocusedWidget(Event.GetUserIndex()) == Viewport ||
				App.HasUserFocusedDescendants(Viewport.ToSharedRef(), Event.GetUserIndex());
			return bFocused ? Ending : nullptr;
		}
		virtual bool HandleKeyUpEvent(FSlateApplication&, const FKeyEvent& Event) override
		{
			if (UPDEndingWidget* Ending = FindEndingTarget(Event))
			{
				return Ending->HandleSkipInputUp(Event.GetKey());
			}
			UPDUISubsystem* Owner = UI.Get();
			const ULocalPlayer* Player = Owner ? Owner->GetLocalPlayer() : nullptr;
			if (!Player || Event.GetUserIndex() != Player->GetControllerId()) return false;
			return Owner->HandleRaidHUDKeyUp(Event.GetKey());
		}
		virtual bool HandleMouseButtonUpEvent(FSlateApplication&, const FPointerEvent& Event) override
		{
			UPDEndingWidget* Ending = FindEndingTarget(Event);
			return Ending && Ending->HandleSkipInputUp(Event.GetEffectingButton());
		}
		virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication&, const FPointerEvent& Event) override
		{
			UPDEndingWidget* Ending = FindEndingTarget(Event);
			return Ending && Ending->HandleSkipInputDown(Event.GetEffectingButton(), true);
		}
		virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent& Event) override
		{
			if (UPDEndingWidget* Ending = FindEndingTarget(Event))
			{
				return Ending->HandleSkipInputDown(Event.GetKey(), Event.IsRepeat());
			}
			UPDUISubsystem* Owner = UI.Get();
			if (!Owner || Event.IsRepeat())
			{
				return false;
			}
			const ULocalPlayer* Player = Owner->GetLocalPlayer();
			// Never steal Escape from editor text fields, another PIE window or another local player.
			if (!Player || Event.GetUserIndex() != Player->GetControllerId() ||
				!Player->ViewportClient || !Player->ViewportClient->Viewport ||
				!Player->ViewportClient->Viewport->HasFocus())
			{
				return false;
			}
			// 촬영용 UI 숨김 토글. 콘솔이 없는 Shipping 패키지에서도 쓸 수 있게 키로 받는다.
			if (Event.GetKey() == EKeys::F10)
			{
				ToggleCaptureUIHidden(Player->ViewportClient);
				return true;
			}
			if (Owner->IsRaidCinematicActive()) return true;
			if (Owner->HandleJournalShortcut(Event.GetKey())) return true;
			if (Owner->HandleRaidHUDKey(Event.GetKey())) return true;
			return Event.GetKey() == EKeys::Escape && Owner->OpenGameMenu();
		}
		virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication&, const FPointerEvent& Event, const FPointerEvent*) override
		{
			if (FindEndingTarget(Event)) return true;
			const auto* Player = UI.IsValid() ? UI->GetLocalPlayer() : nullptr;
			if (!Player || Event.GetUserIndex() != Player->GetControllerId() || !Player->ViewportClient ||
				!Player->ViewportClient->Viewport || !Player->ViewportClient->Viewport->HasFocus()) return false;
			return UI->HandleRaidHUDWheel(Event.GetWheelDelta());
		}
		virtual bool HandleMouseButtonDownEvent(FSlateApplication& App, const FPointerEvent& Event) override
		{
			if (UPDEndingWidget* Ending = FindEndingTarget(Event))
			{
				return Ending->HandleSkipInputDown(Event.GetEffectingButton(), false);
			}
			const auto* Player = UI.IsValid() ? UI->GetLocalPlayer() : nullptr;
			if (Player && Event.GetUserIndex()==Player->GetControllerId() && Player->ViewportClient && Event.GetEffectingButton()==EKeys::LeftMouseButton)
				if (const auto ViewportWidget=Player->ViewportClient->GetGameViewportWidget(); ViewportWidget.IsValid()
					&& ViewportWidget->GetTickSpaceGeometry().IsUnderLocation(Event.GetScreenSpacePosition()))
				{
					const FWidgetPath PointerPath=App.LocateWindowUnderMouse(Event.GetScreenSpacePosition(),App.GetInteractiveTopLevelWindows(),false,Event.GetUserIndex());
					if(PointerPath.IsValid() && PointerPath.GetWindow()==App.FindWidgetWindow(ViewportWidget.ToSharedRef())) UI->DismissQuestNotice();
				}
			if (Player && Event.GetUserIndex() == Player->GetControllerId() && Player->ViewportClient &&
				Player->ViewportClient->Viewport && Player->ViewportClient->Viewport->HasFocus()) UI->CancelRaidHUDLists();
			return false; // 원래 사격·회복 입력은 그대로 전투 코드에 전달한다.
		}
	private:
		TWeakObjectPtr<UPDUISubsystem> UI;
	};
}

bool UPDUISubsystem::IsGameplayWorld() const
{
	const UWorld* World = GetWorld();
	const FName MenuMap = GetDefault<UPDUISettings>()->MainMenuMap;
	return World && World->IsGameWorld() && !MenuMap.IsNone() &&
		!World->GetMapName().EndsWith(MenuMap.ToString());
}

bool UPDUISubsystem::OpenGameMenu()
{
	if (!IsGameplayWorld() || !PrimaryLayout)
	{
		return false;
	}
	for (const EPDUILayer Layer : { EPDUILayer::GameMenu, EPDUILayer::Menu, EPDUILayer::Overlay, EPDUILayer::Modal })
	{
		if (const auto* Stack = PrimaryLayout->GetLayerStack(Layer); Stack && Stack->GetActiveWidget())
		{
			return false;
		}
	}
	return PushWidgetToLayer(EPDUILayer::GameMenu, GetDefault<UPDUISettings>()->GameMenuClass.LoadSynchronous()) != nullptr;
}

bool UPDUISubsystem::IsInStation() const
{
	const UWorld* World = GetWorld();
	return World && World->GetGameState<APDStationGameState>() != nullptr;
}

UPDStationViewModel* UPDUISubsystem::FindStationViewModel() const
{
	for (UPDViewModelBase* ViewModel : ViewModels)
	{
		if (UPDStationViewModel* Station = Cast<UPDStationViewModel>(ViewModel))
		{
			return Station;
		}
	}
	return nullptr;
}

bool UPDUISubsystem::IsInRaid() const
{
	const UWorld* World = GetWorld();
	return World && World->GetGameState<APDRaidGameState>() != nullptr;
}

bool UPDUISubsystem::CanLeaveRaid() const
{
	const UWorld* World = GetWorld();
	const APDRaidGameState* Raid = World ? World->GetGameState<APDRaidGameState>() : nullptr;
	const APlayerController* Controller = World ? GetLocalPlayer()->GetPlayerController(World) : nullptr;
	const APlayerState* PlayerState = Controller ? Controller->PlayerState.Get() : nullptr;
	// 서버는 로딩 중과 진행 중에만 받는다. 이미 나가는 중이거나 방장이 레이드를 닫는 중이면 다시 보내지 않는다.
	if (!Raid || !PlayerState || bRaidLeavePending) return false;
	const auto* Instance = GetLocalPlayer()->GetGameInstance();
	const auto* Flow = Instance ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	return (Flow && Flow->CanRetryApprovedMenuReturn()) || (!Raid->HasMatchEnded() && !Raid->IsPlayerExiting(PlayerState));
}

void UPDUISubsystem::SetRaidCinematicActive(bool bActive)
{
	if (bActive && PrimaryLayout && !PreRaidCinematicVisibility.IsSet())
	{
		CancelRaidHUDLists();
		PreRaidCinematicVisibility = PrimaryLayout->GetVisibility();
		PrimaryLayout->SetVisibility(ESlateVisibility::Hidden);
	}
	else if (!bActive && PreRaidCinematicVisibility.IsSet())
	{
		if (PrimaryLayout)
		{
			PrimaryLayout->SetVisibility(PreRaidCinematicVisibility.GetValue());
		}
		PreRaidCinematicVisibility.Reset();
	}
}

void UPDUISubsystem::AcknowledgeRaidResult()
{
	UGameInstance* Instance = GetLocalPlayer()->GetGameInstance();
	if (UPDLoadingScreenSubsystem* Loading = Instance ? Instance->GetSubsystem<UPDLoadingScreenSubsystem>() : nullptr)
	{
		Loading->AcknowledgeRaidResult(GetWorld());
	}
	if (APDPlayerController* Controller = GetWorld() ? Cast<APDPlayerController>(GetLocalPlayer()->GetPlayerController(GetWorld())) : nullptr)
	{
		if (const APDRaidGameState* State = GetWorld()->GetGameState<APDRaidGameState>())
		{
			Controller->ServerAcknowledgeRaidResult(State->GetRaidId());
		}
	}
}

bool UPDUISubsystem::PresentStationRaidResult(bool bExtracted)
{
	return IsInStation() && PrimaryLayout && PrimaryLayout->IsInViewport()
		&& PushRaidResult([bExtracted](UPDRaidResultWidget& Widget)
		{
			Widget.SetupForStation(bExtracted);
		});
}

bool UPDUISubsystem::PushRaidResult(TFunctionRef<void(UPDRaidResultWidget&)> Setup)
{
	if (UCommonActivatableWidgetStack* Stack = PrimaryLayout ? PrimaryLayout->GetLayerStack(EPDUILayer::Modal) : nullptr)
	{
		const TSubclassOf<UPDRaidResultWidget> ResultClass = UPDRaidResultWidget::GetPresentationClass();
		if (!ResultClass) return false;
		// The card owns its fade, including the handoff from the loading overlay.
		const float TransitionDuration = Stack->GetTransitionDuration();
		Stack->SetTransitionDuration(0.0f);
		RaidResultWidget = Stack->AddWidget<UPDRaidResultWidget>(ResultClass, Setup);
		Stack->SetTransitionDuration(TransitionDuration);
		return RaidResultWidget.IsValid();
	}
	return false;
}

void UPDUISubsystem::DismissRaidResult()
{
	ResetRaidEndPresentation();
	if (UPDRaidResultWidget* Widget = RaidResultWidget.Get())
	{
		RaidResultWidget.Reset();
		Widget->CloseForTravel();
		if (auto* Stack = PrimaryLayout ? PrimaryLayout->GetLayerStack(EPDUILayer::Modal) : nullptr)
		{
			// The result has already faded out or the loading overlay is taking over.
			const float TransitionDuration = Stack->GetTransitionDuration();
			Stack->SetTransitionDuration(0.0f);
			RemoveWidget(Widget);
			Stack->SetTransitionDuration(TransitionDuration);
		}
		else
		{
			RemoveWidget(Widget);
		}
	}
}

bool UPDUISubsystem::CanRequestGameExit(const bool bQuitApplication) const
{
	if (!IsGameplayWorld())
	{
		return false;
	}
	if (IsInStation())
	{
		// 정거장은 네트워크 코어가 저장을 맡기고 개인 거점으로 보낸다. 방장의 나가기는 종료 투표 시작이며, 가능 여부는 뷰모델이 본다.
		const UPDStationViewModel* Station = FindStationViewModel();
		return !bQuitApplication && Station && Station->CanLeaveStation();
	}
	if (IsInRaid())
	{
		// 레이드 중 게임 종료는 막고 먼저 레이드에서 나가게 한다. 결과(탈출·손실)는 서버가 확정한다.
		return !bQuitApplication && CanLeaveRaid();
	}
	// 세션 정리·이동은 네트워크 코어가 OnGameExitRequested로 처리한다. 연결 전에는 세션이 없는 단독 게임만 직접 나간다.
	return OnGameExitRequested.IsBound() || GetWorld()->GetNetMode() == NM_Standalone;
}

bool UPDUISubsystem::RequestGameExit(bool bQuitApplication)
{
	if (!CanRequestGameExit(bQuitApplication))
	{
		return false;
	}
	if (IsInStation())
	{
		UPDStationViewModel* Station = FindStationViewModel();
		return Station && Station->RequestLeaveStation();
	}
	if (IsInRaid())
	{
		return RequestLeaveRaid();
	}
	if (OnGameExitRequested.IsBound())
	{
		OnGameExitRequested.Broadcast(bQuitApplication);
		return true;
	}
	APlayerController* Controller = GetLocalPlayer()->GetPlayerController(GetWorld());
	if (!Controller)
	{
		return false;
	}
	FString PackageName;
	if (!bQuitApplication && !UPDTutorialSubsystem::ResolveMapPackageName(GetDefault<UPDUISettings>()->MainMenuMap, PackageName))
	{
		UE_LOG(LogPDUI, Error, TEXT("Cannot resolve the main menu map."));
		return false;
	}
	if (bQuitApplication)
	{
		UKismetSystemLibrary::QuitGame(this, Controller, EQuitPreference::Quit, false);
	}
	else
	{
		UGameplayStatics::OpenLevel(this, FName(PackageName));
	}
	return true;
}

void UPDUISubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ThisClass::HandlePostLoadMap);
}

void UPDUISubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	PostLoadMapHandle.Reset();
	DestroyPrimaryLayout();
	RemoveUIInputMapping();

	for (UPDViewModelBase* ViewModel : ViewModels)
	{
		ViewModel->DeinitializeViewModel();
	}
	ViewModels.Reset();

	Super::Deinitialize();
}

void UPDUISubsystem::PlayerControllerChanged(APlayerController* NewPlayerController)
{
	Super::PlayerControllerChanged(NewPlayerController);

	// A new controller (e.g. after travel) gets a fresh layout; the old one belongs to the previous world.
	DestroyPrimaryLayout();
	if (NewPlayerController)
	{
		CreatePrimaryLayout(NewPlayerController);
		AddUIInputMapping();
	}

	for (UPDViewModelBase* ViewModel : ViewModels)
	{
		ViewModel->HandlePlayerControllerChanged(NewPlayerController);
	}
}

UCommonActivatableWidget* UPDUISubsystem::PushWidgetToLayer(EPDUILayer Layer, TSubclassOf<UCommonActivatableWidget> WidgetClass)
{
	if (!PrimaryLayout)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Cannot push %s: the primary layout does not exist yet."), *GetNameSafe(WidgetClass));
		return nullptr;
	}

	return PrimaryLayout->PushWidgetToLayer(Layer, WidgetClass);
}

void UPDUISubsystem::RemoveWidget(UCommonActivatableWidget* Widget)
{
	if (PrimaryLayout)
	{
		PrimaryLayout->RemoveWidget(Widget);
	}
}

UPDViewModelBase* UPDUISubsystem::FindOrCreateViewModel(TSubclassOf<UPDViewModelBase> ViewModelClass)
{
	if (!ViewModelClass || ViewModelClass->HasAnyClassFlags(CLASS_Abstract))
	{
		UE_LOG(LogPDUI, Warning, TEXT("Cannot create a viewmodel of class %s."), *GetNameSafe(ViewModelClass));
		return nullptr;
	}

	for (UPDViewModelBase* ViewModel : ViewModels)
	{
		if (ViewModel->GetClass() == ViewModelClass)
		{
			return ViewModel;
		}
	}

	UPDViewModelBase* ViewModel = NewObject<UPDViewModelBase>(this, ViewModelClass);
	ViewModels.Add(ViewModel);
	ViewModel->InitializeViewModel(GetLocalPlayer());
	return ViewModel;
}

void UPDUISubsystem::CreatePrimaryLayout(APlayerController* PlayerController)
{
	const TSubclassOf<UPDPrimaryLayoutWidget> LayoutClass = GetDefault<UPDUISettings>()->PrimaryLayoutClass.LoadSynchronous();
	if (!LayoutClass)
	{
		UE_LOG(LogPDUI, Error, TEXT("Primary layout class is not set or failed to load. Check Project Settings > Game > PADO UI."));
		return;
	}

	PrimaryLayout = CreateWidget<UPDPrimaryLayoutWidget>(PlayerController, LayoutClass);
	if (PrimaryLayout)
	{
		PrimaryLayout->AddToPlayerScreen();
		if (FSlateApplication::IsInitialized())
		{
			GameMenuInputProcessor = MakeShared<FPDGameMenuInputProcessor>(this);
			FSlateApplication::Get().RegisterInputPreProcessor(GameMenuInputProcessor, 0);
		}
		const UPDUISettings* Settings = GetDefault<UPDUISettings>();
		if (PlayerController->GetWorld() &&
			PlayerController->GetWorld()->GetMapName().EndsWith(Settings->MainMenuMap.ToString()))
		{
			PushWidgetToLayer(EPDUILayer::Menu, Settings->MainMenuClass.LoadSynchronous());
		}
		else
		{
			// Empty stacks do not activate a CommonUI leaf. Reset the menu capture carried across travel.
			RestoreGameplayInput();
			PlayerController->GetWorld()->GetTimerManager().SetTimerForNextTick(
				FTimerDelegate::CreateWeakLambda(this, [this] { RestoreGameplayInput(); }));
			WorldScreenAttempts = 0;
			OpenWorldScreens();
			BindServiceCommands(PlayerController);
		}
		// 메뉴 복귀 후에도 로컬 프로필의 저장·재시도 상태를 표시합니다.
		auto* SaveClass=LoadClass<UPDSaveStatusWidget>(nullptr,TEXT("/Game/PADO/UI/Save/WBP_SaveStatus.WBP_SaveStatus_C"));
		if (!SaveClass) SaveClass=UPDSaveStatusWidget::StaticClass();
		SaveStatusWidget = CreateWidget<UPDSaveStatusWidget>(PlayerController,SaveClass);
		if (SaveStatusWidget) SaveStatusWidget->AddToPlayerScreen(100);
		UE_LOG(LogPDUI, Log, TEXT("Created primary layout %s for %s (net mode %d)."),
			*GetNameSafe(PrimaryLayout), *GetNameSafe(PlayerController), static_cast<int32>(PlayerController->GetNetMode()));
	}
}

void UPDUISubsystem::RestoreGameplayInput()
{
	if (!PrimaryLayout || !IsGameplayWorld()) return;
	// 원격 참가자의 임시 컨트롤러는 아직 Enhanced Input을 만들지 않았을 수 있습니다.
	const APlayerController* Controller = PrimaryLayout->GetOwningPlayer();
	if (!Controller || !Controller->PlayerInput) return;
	for (const EPDUILayer Layer : { EPDUILayer::GameMenu, EPDUILayer::Menu, EPDUILayer::Overlay, EPDUILayer::Modal })
	{
		const auto* Stack = PrimaryLayout->GetLayerStack(Layer);
		if (Stack && Stack->GetActiveWidget()) return;
	}
	if (UCommonUIActionRouterBase* Router = UCommonUIActionRouterBase::Get(*PrimaryLayout))
	{
		Router->SetActiveUIInputConfig(UPDActivatableWidget::MakeInputConfig(
			EPDUIInputMode::Game, EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown), this);
		UE_LOG(LogPDUI, Log, TEXT("Gameplay layout initialized; restoring game input and mouse capture."));
	}
}

bool UPDUISubsystem::RequestLeaveRaid()
{
	UWorld* World = GetWorld();
	APDPlayerController* Controller = World ? Cast<APDPlayerController>(GetLocalPlayer()->GetPlayerController(World)) : nullptr;
	UGameInstance* Instance = GetLocalPlayer()->GetGameInstance();
	UPDGameFlowSubsystem* Flow = Instance ? Instance->GetSubsystem<UPDGameFlowSubsystem>() : nullptr;
	if (!Controller || !Flow || !CanLeaveRaid())
	{
		return false;
	}
	if (!Flow->CanRetryApprovedMenuReturn())
	{
		RaidLeaveController = Controller;
		Controller->OnStationRequestResult.AddUniqueDynamic(this, &ThisClass::HandleRaidLeaveResult);
	}
	RaidLeaveFlow = Flow;
	Flow->OnFlowFailureDetailed.AddUniqueDynamic(this, &ThisClass::HandleRaidLeaveFlowFailure);
	bRaidLeavePending = true;
	// 가이드의 통합 나가기다. 레이드면 서버가 개인 이탈(방장은 레이드 종료)을 판정하고, 승인 뒤 복귀 재시도도 맡는다.
	Flow->RequestLeaveSession();
	return true;
}

void UPDUISubsystem::HandleRaidLeaveResult(const FName Request, const bool bSuccess, const FString& Reason)
{
	static const FName LeaveRaidRequest(TEXT("LeaveRaid"));
	if (!bRaidLeavePending || Request != LeaveRaidRequest)
	{
		return;
	}
	if (APDPlayerController* Controller = RaidLeaveController.Get())
	{
		Controller->OnStationRequestResult.RemoveDynamic(this, &ThisClass::HandleRaidLeaveResult);
	}
	RaidLeaveController.Reset();
	if (bSuccess)
	{
		// 승인되면 서버가 결과를 확정하고 개인 거점으로 보낸다. 이동하면 메뉴가 함께 사라진다.
		return;
	}
	ResetRaidLeaveRequest();
	UE_LOG(LogPDUI, Log, TEXT("Raid leave rejected: %s"), *Reason);
	NotifyGameExitFailed(UPDStationViewModel::ReasonText(Reason, Request).ToString());
}

void UPDUISubsystem::HandleRaidLeaveFlowFailure(const FPDSessionOperationResult& Result)
{
	const auto* Flow = RaidLeaveFlow.Get();
	if (!bRaidLeavePending || !Flow || !Result.RequestId.IsValid() || Result.RequestId != Flow->GetActiveRequestId()
		|| (Result.Operation != EPDSessionOperation::Leave && Result.Operation != EPDSessionOperation::ReturnToMenu)
		|| Result.Code == EPDSessionResultCode::None || Result.Code == EPDSessionResultCode::Success) return;

	ResetRaidLeaveRequest();
	NotifyGameExitFailed(UPDStationViewModel::LeaveFailureText(Result.Code).ToString());
}

void UPDUISubsystem::ResetRaidLeaveRequest()
{
	if (auto* Controller = RaidLeaveController.Get())
		Controller->OnStationRequestResult.RemoveDynamic(this, &ThisClass::HandleRaidLeaveResult);
	if (auto* Flow = RaidLeaveFlow.Get())
		Flow->OnFlowFailureDetailed.RemoveDynamic(this, &ThisClass::HandleRaidLeaveFlowFailure);
	RaidLeaveController.Reset();
	RaidLeaveFlow.Reset();
	bRaidLeavePending = false;
}

UPDConfirmDialogWidget* UPDUISubsystem::ShowConfirmDialog(FPDConfirmDialogArgs Args)
{
	TSubclassOf<UPDConfirmDialogWidget> DialogClass = GetDefault<UPDUISettings>()->ConfirmDialogClass.LoadSynchronous();
	if (!DialogClass)
	{
		DialogClass = LoadClass<UPDConfirmDialogWidget>(nullptr, TEXT("/Game/PADO/UI/Common/WBP_ConfirmDialog.WBP_ConfirmDialog_C"));
	}
	UCommonActivatableWidgetStack* Stack = PrimaryLayout ? PrimaryLayout->GetLayerStack(EPDUILayer::Modal) : nullptr;
	if (!DialogClass || !Stack)
	{
		// 확인 없이 진행하면 위험한 선택이 실행될 수 있어 아무것도 하지 않는다.
		UE_LOG(LogPDUI, Warning, TEXT("Confirm dialog could not be shown (class %s, modal layer %s)."), *GetNameSafe(DialogClass), Stack ? TEXT("ok") : TEXT("missing"));
		return nullptr;
	}
	return Stack->AddWidget<UPDConfirmDialogWidget>(DialogClass, [&Args](UPDConfirmDialogWidget& Dialog)
	{
		Dialog.Setup(MoveTemp(Args));
	});
}

void UPDUISubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!LoadedWorld || !LocalPlayer || LoadedWorld->GetGameInstance() != LocalPlayer->GetGameInstance())
	{
		return;
	}
	// 맵이 바뀌면 지난 맵의 레이드 나가기 대기는 끝났다.
	ResetRaidEndPresentation();
	ResetRaidLeaveRequest();
	APlayerController* PlayerController = LocalPlayer && LoadedWorld ? LocalPlayer->GetPlayerController(LoadedWorld) : nullptr;
	if (!PlayerController)
	{
		// 이 플레이어의 컨트롤러가 아직 새 맵에 없다. 생기면 PlayerControllerChanged에서 처리한다.
		return;
	}

	// Seamless Travel은 컨트롤러를 유지하지만 이전 월드의 위젯은 화면에서 빠진다.
	// 클라이언트 첫 접속의 임시 컨트롤러처럼 다른 컨트롤러면 PlayerControllerChanged가 처리한다.
	if (PrimaryLayout && PrimaryLayout->GetOwningPlayer() == PlayerController && !PrimaryLayout->IsInViewport())
	{
		UE_LOG(LogPDUI, Log, TEXT("Map %s loaded with the same controller; rebuilding the primary layout."), *GetNameSafe(LoadedWorld));
		DestroyPrimaryLayout();
		CreatePrimaryLayout(PlayerController);
		AddUIInputMapping();
	}

	for (UPDViewModelBase* ViewModel : ViewModels)
	{
		ViewModel->HandleWorldChanged();
	}
}

void UPDUISubsystem::OpenWorldScreens()
{
	APlayerController* PlayerController = PrimaryLayout ? PrimaryLayout->GetOwningPlayer() : nullptr;
	UWorld* World = PlayerController ? PlayerController->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	AGameStateBase* GameState = World->GetGameState();
	if (!GameState || !PlayerController->PlayerInput)
	{
		// 클라이언트는 GameState 복제와 실제 컨트롤러의 입력 초기화가 늦을 수 있다.
		if (++WorldScreenAttempts < 40)
		{
			World->GetTimerManager().SetTimer(WorldScreenTimer, FTimerDelegate::CreateUObject(this, &ThisClass::OpenWorldScreens), 0.25f, false);
		}
		return;
	}

	const UPDUISettings* Settings = GetDefault<UPDUISettings>();
	if (GameState->IsA<APDStationGameState>())
	{
		TSubclassOf<UCommonActivatableWidget> HUDClass = Settings->StationHUDClass.LoadSynchronous();
		if (UPDStationHUDWidget::FindMenuCamera(GameState))
		{
			if (auto* HubClass = LoadClass<UPDStationHUDWidget>(nullptr, TEXT("/Game/PADO/UI/Station/WBP_StationHub.WBP_StationHub_C"))) HUDClass = HubClass;
		}
		const UCommonActivatableWidget* Current = PrimaryLayout->GetLayerStack(EPDUILayer::HUD) ? PrimaryLayout->GetLayerStack(EPDUILayer::HUD)->GetActiveWidget() : nullptr;
		if (!HUDClass) HUDClass=LoadClass<UPDStationHUDWidget>(nullptr,TEXT("/Game/PADO/UI/Station/WBP_StationHUD.WBP_StationHUD_C"));
		if (!HUDClass) HUDClass=UPDStationHUDWidget::StaticClass();
		if (!Current || !Current->IsA(HUDClass))
		{
			PushWidgetToLayer(EPDUILayer::HUD, HUDClass);
		}
		BindStationPrepInput(PlayerController);
	}
	else
	{
		if (RaidEndStage != ERaidEndStage::None) return;
		TSubclassOf<UCommonActivatableWidget> HUDClass = Settings->RaidHUDClass.LoadSynchronous();
		if (!HUDClass) HUDClass = UPDRaidHUDWidget::StaticClass();
		const auto* Stack = PrimaryLayout->GetLayerStack(EPDUILayer::HUD);
		if (!Stack || !Stack->GetActiveWidget() || !Stack->GetActiveWidget()->IsA(HUDClass)) PushWidgetToLayer(EPDUILayer::HUD, HUDClass);
		if (GameState->IsA<APDRaidGameState>() && !GameState->HasMatchStarted())
		{
			TSubclassOf<UCommonActivatableWidget> LoadingClass = Settings->RaidLoadingClass.LoadSynchronous();
			if (!LoadingClass) LoadingClass=LoadClass<UPDRaidLoadingWidget>(nullptr,TEXT("/Game/PADO/UI/Raid/WBP_RaidLoading.WBP_RaidLoading_C"));
			if (!LoadingClass) LoadingClass=UPDRaidLoadingWidget::StaticClass();
			PushWidgetToLayer(EPDUILayer::Modal, LoadingClass);
		}
	}
}

bool UPDUISubsystem::NotifyDamageDirection(const FVector2D& WorldDirection)
{
	const auto* HUDStack = PrimaryLayout ? PrimaryLayout->GetLayerStack(EPDUILayer::HUD) : nullptr;
	if (auto* HUD = HUDStack ? Cast<UPDRaidHUDWidget>(HUDStack->GetActiveWidget()) : nullptr)
	{
		return HUD->ShowDamageDirection(WorldDirection);
	}
	return false;
}

bool UPDUISubsystem::NotifyAttacker(const AActor* Attacker)
{
	const auto* HUDStack = PrimaryLayout ? PrimaryLayout->GetLayerStack(EPDUILayer::HUD) : nullptr;
	if (auto* HUD = HUDStack ? Cast<UPDRaidHUDWidget>(HUDStack->GetActiveWidget()) : nullptr)
	{
		return HUD->ShowAttackerMarker(Attacker);
	}
	return false;
}

bool UPDUISubsystem::HandleRaidHUDKey(FKey Key)
{
	if (!PrimaryLayout || IsWindowOpen()) return false;
	const auto* HUDStack = PrimaryLayout->GetLayerStack(EPDUILayer::HUD);
	if (!HUDStack || (!Cast<UPDRaidHUDWidget>(HUDStack->GetActiveWidget()) &&
		!Cast<UPDStationHUDWidget>(HUDStack->GetActiveWidget()))) return false;
	const auto* State = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	if (State && (!State->HasMatchStarted() || State->HasMatchEnded())) return false;
	const UPDUISettings* Settings = GetDefault<UPDUISettings>();
	UPDRaidHUDViewModel* VM = FindOrCreateViewModel<UPDRaidHUDViewModel>();
	if (Key == Settings->ExtractionListKey && State) { VM->ToggleExtractionList(); return true; }
	// 지도는 레이드에만 있다. 열린 지도는 M·Tab·Esc를 스스로 받아 닫는다.
	if (Key == Settings->MapKey && State)
	{
		VM->CancelLists();
		auto* MapClass=LoadClass<UPDMapScreenWidget>(nullptr,TEXT("/Game/PADO/UI/Map/WBP_MapScreen.WBP_MapScreen_C"));
		PushWidgetToLayer(EPDUILayer::Menu,MapClass?MapClass:UPDMapScreenWidget::StaticClass());
		return true;
	}
	if (Key == Settings->AmmoListKey)
	{
		// 목록이 이미 열려 있으면 예전처럼 한 번 더 눌러 확정한다.
		if (VM->bAmmoListOpen)
		{
			AmmoKeyPressedAt = -1.0;
			VM->ToggleAmmoList();
			return true;
		}
		// 짧게 눌렀는지 길게 눌렀는지는 키를 떼거나 시간이 지나야 안다.
		AmmoKeyPressedAt = FPlatformTime::Seconds();
		bAmmoKeyHoldOpened = false;
		return true;
	}
	if (Key == EKeys::Escape) return VM->CancelLists();
	if (Key == EKeys::E || Key == EKeys::One || Key == EKeys::Two || Key == EKeys::Three ||
		Key == EKeys::Four || Key == EKeys::Five || Key == EKeys::Six) VM->CancelLists();
	return false;
}

bool UPDUISubsystem::HandleRaidHUDKeyUp(FKey Key)
{
	if (Key != GetDefault<UPDUISettings>()->AmmoListKey || AmmoKeyPressedAt < 0.0) return false;
	AmmoKeyPressedAt = -1.0;
	UPDRaidHUDViewModel* VM = nullptr;
	for (UPDViewModelBase* Base : ViewModels)
	{
		if ((VM = Cast<UPDRaidHUDViewModel>(Base)) != nullptr) break;
	}
	// 누르는 동안 창이 열렸거나 시네마틱이 시작됐으면 아무것도 하지 않는다.
	if (!VM || !PrimaryLayout || IsWindowOpen() || IsRaidCinematicActive()) return true;
	if (bAmmoKeyHoldOpened)
	{
		// 길게 눌러 연 목록은 휠로 고른 뒤 키를 떼면 확정한다. Esc·클릭으로 이미 닫혔으면 그대로 둔다.
		if (VM->bAmmoListOpen) VM->ToggleAmmoList();
	}
	else
	{
		VM->QuickSwitchAmmo();
	}
	bAmmoKeyHoldOpened = false;
	return true;
}

void UPDUISubsystem::TickRaidHUDKeyHold(bool bViewportFocused)
{
	if (AmmoKeyPressedAt < 0.0 || bAmmoKeyHoldOpened) return;
	// 키를 누른 채 포커스를 잃으면 뗌 입력이 오지 않을 수 있으니 이번 누르기를 버린다.
	if (!bViewportFocused) { AmmoKeyPressedAt = -1.0; return; }
	if (FPlatformTime::Seconds() - AmmoKeyPressedAt < GetDefault<UPDUISettings>()->AmmoListHoldSeconds) return;
	bAmmoKeyHoldOpened = true;
	if (!PrimaryLayout || IsWindowOpen() || IsRaidCinematicActive()) return;
	UPDRaidHUDViewModel* VM = FindOrCreateViewModel<UPDRaidHUDViewModel>();
	if (!VM->bAmmoListOpen) VM->ToggleAmmoList();
}

bool UPDUISubsystem::HandleRaidHUDWheel(float Delta)
{
	if (!PrimaryLayout || IsWindowOpen() || FMath::IsNearlyZero(Delta)) return false;
	for (UPDViewModelBase* Base : ViewModels)
	{
		if (auto* VM = Cast<UPDRaidHUDViewModel>(Base); VM && VM->bAmmoListOpen)
		{
			VM->CycleAmmo(Delta < 0.f ? 1 : -1);
			return true;
		}
	}
	return false;
}

void UPDUISubsystem::CancelRaidHUDLists()
{
	AmmoKeyPressedAt = -1.0;
	bAmmoKeyHoldOpened = false;
	for (UPDViewModelBase* Base : ViewModels)
	{
		if (auto* VM = Cast<UPDRaidHUDViewModel>(Base)) VM->CancelLists();
	}
}

void UPDUISubsystem::BindStationPrepInput(APlayerController* PlayerController)
{
	UnbindStationPrepInput();

	const UPDUISettings* Settings = GetDefault<UPDUISettings>();
	const UInputAction* Action = Settings->StationPrepAction.IsNull()
		? LoadObject<UInputAction>(nullptr, TEXT("/Game/PADO/UI/Input/IA_UI_StationPrep.IA_UI_StationPrep"))
		: Settings->StationPrepAction.LoadSynchronous();
	UEnhancedInputComponent* Input = PlayerController ? Cast<UEnhancedInputComponent>(PlayerController->InputComponent) : nullptr;
	if (!Action || !Input)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Station prep input is unavailable (action %s, input component %s)."), *GetNameSafe(Action), *GetNameSafe(Input));
		return;
	}
	StationPrepBindingHandle = Input->BindAction(Action, ETriggerEvent::Started, this, &ThisClass::HandleStationPrepAction).GetHandle();
	StationPrepInputComponent = Input;
}

void UPDUISubsystem::UnbindStationPrepInput()
{
	if (UEnhancedInputComponent* Input = StationPrepInputComponent.Get())
	{
		Input->RemoveBindingByHandle(StationPrepBindingHandle);
	}
	StationPrepInputComponent.Reset();
	StationPrepBindingHandle = 0;
}

bool UPDUISubsystem::IsFullMenuOpen() const
{
	if (!PrimaryLayout)
	{
		return false;
	}
	for (const EPDUILayer Layer : { EPDUILayer::Menu, EPDUILayer::Overlay, EPDUILayer::Modal })
	{
		const UCommonActivatableWidgetContainerBase* Stack = PrimaryLayout->GetLayerStack(Layer);
		if (Stack && Stack->GetActiveWidget())
		{
			return true;
		}
	}
	return false;
}

bool UPDUISubsystem::IsWindowOpen() const
{
	if (!PrimaryLayout)
	{
		return false;
	}
	for (const EPDUILayer Layer : { EPDUILayer::GameMenu, EPDUILayer::Menu, EPDUILayer::Overlay, EPDUILayer::Modal })
	{
		const UCommonActivatableWidgetContainerBase* Stack = PrimaryLayout->GetLayerStack(Layer);
		if (Stack && Stack->GetActiveWidget())
		{
			return true;
		}
	}
	return false;
}

void UPDUISubsystem::HandleStationPrepAction()
{
	if (!PrimaryLayout || IsWindowOpen() || !IsInStation()) return;
	if (auto* Station=FindOrCreateViewModel<UPDStationViewModel>(); Station && !Station->IsLocalHost() && !Station->IsExitVoteActive())
		Station->RequestToggleReady();
}

bool UPDUISubsystem::OpenStationPreparation()
{
	// 다른 창이 열려 있으면 그 창을 먼저 닫게 둔다.
	if (!PrimaryLayout || IsWindowOpen() || !IsInStation()) return false;
	// 문은 HUD 입력 초기화보다 먼저 도착할 수 있다. 현재 캠프 뷰모델을 직접 준비한다.
	const UPDStationViewModel* Station = FindOrCreateViewModel<UPDStationViewModel>();
	if (!Station || Station->IsLocalLeaving()
		|| Station->GetPhase() != EPDStationPhase::StationOpen)
	{
		return false;
	}
	TSubclassOf<UCommonActivatableWidget> PrepClass = GetDefault<UPDUISettings>()->StationPrepClass.LoadSynchronous();
	return PushWidgetToLayer(EPDUILayer::Menu, PrepClass ? PrepClass : TSubclassOf<UCommonActivatableWidget>(UPDStationPrepWidget::StaticClass())) != nullptr;
}

void UPDUISubsystem::BindServiceCommands(APlayerController* PlayerController)
{
	UnbindServiceCommands();
	UPDInventoryCommandComponent* Commands = PlayerController ? PlayerController->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr;
	if (!Commands)
	{
		return;
	}
	ServiceCommands = Commands;
	ServiceChangedHandle = Commands->OnOpenedServiceChanged.AddUObject(this, &ThisClass::HandleOpenedServiceChanged);
	HandleOpenedServiceChanged();
}

void UPDUISubsystem::UnbindServiceCommands()
{
	bStationServiceReturnPending = false;
	StationReturnNPC.Reset();
	if (UPDInventoryCommandComponent* Commands = ServiceCommands.Get())
	{
		Commands->OnOpenedServiceChanged.Remove(ServiceChangedHandle);
	}
	ServiceChangedHandle.Reset();
	ServiceCommands.Reset();
	ServiceScreen.Reset();
	ServiceScreenNPC.Reset();
}

void UPDUISubsystem::HandleOpenedServiceChanged()
{
	UPDInventoryCommandComponent* Commands = ServiceCommands.Get();
	const APDServiceNPC* NPC = Commands ? Cast<APDServiceNPC>(Commands->GetOpenedService()) : nullptr;
	UPDNPCTradeWidget* Screen = ServiceScreen.Get();
	if (Screen && Screen->IsActivated() && ServiceScreenNPC.Get() == NPC)
	{
		return;
	}

	// 서버가 이용을 끝냈거나(거리를 벗어남·출격 준비) 다른 NPC로 바뀌었다. 먼저 비워서 이 닫힘이 서버로 다시 가지 않게 한다.
	const bool bRetarget = Screen && Screen->IsActivated() && NPC &&
		NPC->ActorHasTag(TEXT("PD.Station.MenuService")) && ServiceScreenNPC.IsValid() &&
		ServiceScreenNPC->ActorHasTag(TEXT("PD.Station.MenuService"));
	if (!bRetarget)
	{
		ServiceScreen.Reset();
		ServiceScreenNPC.Reset();
		if (Screen && Screen->IsActivated()) RemoveWidget(Screen);
	}
	if (!NPC)
	{
		return;
	}

	const UPDUISettings* Settings = GetDefault<UPDUISettings>();
	TSubclassOf<UPDNPCTradeWidget> ScreenClass = Settings->NPCServiceScreenClass.LoadSynchronous();
	if (!ScreenClass || NPC->ActorHasTag(TEXT("PD.Station.MenuService")))
	{
		if (auto* StationScreen = UPDNPCTradeWidget::LoadStationScreenClass())
			ScreenClass = StationScreen;
	}
	if (!bRetarget) Screen = ScreenClass ? Cast<UPDNPCTradeWidget>(PushWidgetToLayer(EPDUILayer::Menu, ScreenClass)) : nullptr;
	if (!Screen)
	{
		UE_LOG(LogPDUI, Warning, TEXT("NPC screen could not be opened (class %s)."), *GetNameSafe(ScreenClass));
		Commands->CloseService(NPC);
		return;
	}
	ServiceScreen = Screen;
	ServiceScreenNPC = NPC;
	// 창은 다시 쓰일 수 있다(CommonUI 풀). 이전 연결을 지우고 이번 창에만 묶는다.
	if (bRetarget) Screen->OnDeactivated().Remove(ServiceScreenDeactivatedHandle);
	else Screen->OnDeactivated().RemoveAll(this);
	ServiceScreenDeactivatedHandle = Screen->OnDeactivated().AddUObject(this, &ThisClass::HandleServiceScreenDeactivated, TWeakObjectPtr<UPDNPCTradeWidget>(Screen), TWeakObjectPtr<const APDServiceNPC>(NPC));
	if (!bRetarget && NPC->ActorHasTag(TEXT("PD.Station.MenuService")) && PrimaryLayout)
	{
		const auto* HUDLayer = PrimaryLayout->GetLayerStack(EPDUILayer::HUD);
		if (auto* Hub = HUDLayer ? HUDLayer->GetActiveWidget() : nullptr)
		{
			const TWeakObjectPtr<UCommonActivatableWidget> WeakHub(Hub);
			const ESlateVisibility PreviousVisibility = Hub->GetVisibility();
			Hub->SetVisibility(ESlateVisibility::Hidden);
			Screen->OnDeactivated().AddWeakLambda(this, [WeakHub, PreviousVisibility]
			{
				if (auto* Restore = WeakHub.Get()) Restore->SetVisibility(PreviousVisibility);
			});
		}
	}

	// 거래는 아직 연결 전이다. 이전 NPC의 상품을 지워서 "연결 중"으로 보이게 한다.
	if (Screen->ViewModel)
	{
		Screen->ViewModel->ClearShop();
	}
	PDServiceNPCUI::ConfigureScreen(*Screen, *NPC);

	if (bStationServiceReturnPending)
	{
		if (StationReturnNPC.Get() == NPC) Screen->RestoreMenuBookmark(StationReturnBookmark);
		bStationServiceReturnPending = false;
		StationReturnNPC.Reset();
	}
}

void UPDUISubsystem::OpenStationQuest(const FName NpcId,const FName QuestId)
{
	auto* Commands = ServiceCommands.Get();
	if (!IsInStation() || !Commands || NpcId.IsNone()) return;
	for (TActorIterator<APDServiceNPC> It(GetWorld()); It; ++It)
	{
		if (!It->ActorHasTag(TEXT("PD.Station.MenuService")) || It->GetDataHandle().RowName != NpcId || !Commands->CanAccessService(**It)) continue;
		StationReturnNPC = *It;
		StationReturnBookmark = FPDNPCMenuBookmark();
		StationReturnBookmark.ServiceTab = EPDServiceTab::Quest;
		StationReturnBookmark.OfferId = QuestId;
		bStationServiceReturnPending = true;
		Commands->RequestOpenStationService(NpcId);
		return;
	}
}

bool UPDUISubsystem::OpenInventoryFromStationService(UPDNPCTradeWidget& Screen)
{
	auto* Controller = Cast<APDPlayerController>(Screen.GetOwningPlayer());
	const auto* NPC = Cast<APDServiceNPC>(ServiceScreenNPC.Get());
	if (!Controller || ServiceScreen.Get() != &Screen || !NPC || !NPC->ActorHasTag(TEXT("PD.Station.MenuService"))
		|| !IsInStation() || Screen.IsBusy()) return false;
	const auto* Layer = PrimaryLayout ? PrimaryLayout->GetLayerStack(EPDUILayer::Overlay) : nullptr;
	if (!Layer || !Layer->GetWidgetList().IsEmpty()) return false;
	Screen.CapturePopupFocus();
	Controller->RequestOpenInventoryOverlay();
	auto* Inventory = !Layer->GetWidgetList().IsEmpty() ? Cast<UPDInventoryScreenWidget>(Layer->GetWidgetList().Last()) : nullptr;
	if (!Inventory) { Screen.RestorePopupFocus(); return false; }
	// Keep the merchant instance and its draft; closing the overlay only restores focus.
	Inventory->OnDeactivated().AddWeakLambda(&Screen, [Weak = TWeakObjectPtr<UPDNPCTradeWidget>(&Screen), WeakInventory = TWeakObjectPtr<UPDInventoryScreenWidget>(Inventory)]
	{
		auto* Merchant = Weak.Get();
		auto* Closing = WeakInventory.Get();
		if (Closing && Merchant) Closing->OnDeactivated().RemoveAll(Merchant);
		if (Merchant) Merchant->RestorePopupFocus();
	});
	return true;
}

void UPDUISubsystem::HandleServiceScreenDeactivated(TWeakObjectPtr<UPDNPCTradeWidget> Screen, TWeakObjectPtr<const APDServiceNPC> ExpectedNPC)
{
	if (!Screen.IsValid() || ServiceScreen != Screen || ServiceScreenNPC != ExpectedNPC)
	{
		return;
	}
	ServiceScreen.Reset();
	ServiceScreenNPC.Reset();
	UPDInventoryCommandComponent* Commands = ServiceCommands.Get();
	if (Commands && Commands->GetOpenedService())
	{
		Commands->CloseService(ExpectedNPC.Get());
	}
}

void UPDUISubsystem::DestroyPrimaryLayout()
{
	ResetRaidEndPresentation();
	ResetRaidLeaveRequest();
	if (GameMenuInputProcessor && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(GameMenuInputProcessor);
	}
	GameMenuInputProcessor.Reset();
	UnbindStationPrepInput();
	UnbindServiceCommands();
	if (SaveStatusWidget)
	{
		SaveStatusWidget->RemoveFromParent();
		SaveStatusWidget = nullptr;
	}
	if (PrimaryLayout)
	{
		if (UWorld* World = PrimaryLayout->GetWorld())
		{
			World->GetTimerManager().ClearTimer(WorldScreenTimer);
		}
		PrimaryLayout->RemoveFromParent();
		PrimaryLayout = nullptr;
	}
}

void UPDUISubsystem::AddUIInputMapping()
{
	const UPDUISettings* Settings = GetDefault<UPDUISettings>();
	if (!UIInputMapping)
	{
		UIInputMapping = Settings->UIInputMapping.LoadSynchronous();
	}

	if (!UIInputMapping)
	{
		UE_LOG(LogPDUI, Warning, TEXT("UI input mapping is not set or failed to load. Confirm and back actions will not work. Check Project Settings > Game > PADO UI."));
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		if (!InputSubsystem->HasMappingContext(UIInputMapping))
		{
			InputSubsystem->AddMappingContext(UIInputMapping, Settings->UIInputMappingPriority);
		}
	}
}

void UPDUISubsystem::RemoveUIInputMapping()
{
	if (!UIInputMapping)
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		InputSubsystem->RemoveMappingContext(UIInputMapping);
	}
}

#if !UE_BUILD_SHIPPING
namespace PDUIConsole
{
	UPDUISubsystem* FindUISubsystem(const UWorld* World)
	{
		const ULocalPlayer* LocalPlayer = World ? World->GetFirstLocalPlayerFromController() : nullptr;
		return LocalPlayer ? LocalPlayer->GetSubsystem<UPDUISubsystem>() : nullptr;
	}

	bool ParseLayer(const FString& LayerName, EPDUILayer& OutLayer)
	{
		const int64 LayerValue = StaticEnum<EPDUILayer>()->GetValueByNameString(LayerName);
		if (LayerValue == INDEX_NONE)
		{
			UE_LOG(LogPDUI, Warning, TEXT("Unknown UI layer '%s'. Use HUD, GameMenu, Menu or Modal."), *LayerName);
			return false;
		}

		OutLayer = static_cast<EPDUILayer>(LayerValue);
		return true;
	}

	void Push(const TArray<FString>& Args, UWorld* World)
	{
		EPDUILayer Layer;
		UPDUISubsystem* UISubsystem = FindUISubsystem(World);
		if (Args.Num() < 2 || !UISubsystem || !ParseLayer(Args[0], Layer))
		{
			UE_LOG(LogPDUI, Warning, TEXT("Usage: PD.UI.Push <HUD|GameMenu|Menu|Modal> <WidgetAssetPath> (needs a local player)"));
			return;
		}

		// Accept an asset path like /Game/UI/WBP_Foo as well as a full class path.
		FString ClassPath = Args[1];
		if (!ClassPath.Contains(TEXT(".")))
		{
			ClassPath = FString::Printf(TEXT("%s.%s_C"), *ClassPath, *FPackageName::GetShortName(ClassPath));
		}

		const TSubclassOf<UCommonActivatableWidget> WidgetClass = LoadClass<UCommonActivatableWidget>(nullptr, *ClassPath);
		if (!WidgetClass)
		{
			UE_LOG(LogPDUI, Warning, TEXT("Cannot load activatable widget class '%s'."), *ClassPath);
			return;
		}

		UISubsystem->PushWidgetToLayer(Layer, WidgetClass);
	}

	void Pop(const TArray<FString>& Args, UWorld* World)
	{
		EPDUILayer Layer;
		UPDUISubsystem* UISubsystem = FindUISubsystem(World);
		if (Args.Num() < 1 || !UISubsystem || !UISubsystem->GetPrimaryLayout() || !ParseLayer(Args[0], Layer))
		{
			UE_LOG(LogPDUI, Warning, TEXT("Usage: PD.UI.Pop <HUD|GameMenu|Menu|Modal> (needs a local player)"));
			return;
		}

		const UCommonActivatableWidgetStack* LayerStack = UISubsystem->GetPrimaryLayout()->GetLayerStack(Layer);
		if (UCommonActivatableWidget* ActiveWidget = LayerStack ? LayerStack->GetActiveWidget() : nullptr)
		{
			UISubsystem->RemoveWidget(ActiveWidget);
		}
	}

	static FAutoConsoleCommandWithWorldAndArgs PushCommand(
		TEXT("PD.UI.Push"),
		TEXT("Pushes a widget onto a UI layer of the first local player. Usage: PD.UI.Push <HUD|GameMenu|Menu|Modal> <WidgetAssetPath>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Push));

	static FAutoConsoleCommandWithWorldAndArgs PopCommand(
		TEXT("PD.UI.Pop"),
		TEXT("Removes the top widget of a UI layer of the first local player. Usage: PD.UI.Pop <HUD|GameMenu|Menu|Modal>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Pop));
}
#endif
