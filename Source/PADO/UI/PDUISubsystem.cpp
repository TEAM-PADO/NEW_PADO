#include "UI/PDUISubsystem.h"

#include "Blueprint/UserWidget.h"
#include "CommonActivatableWidget.h"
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
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Engine/GameViewportClient.h"
#include "UnrealClient.h"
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
#include "UI/Raid/PDRaidHUDWidget.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"
#include "UI/Station/PDStationHUDWidget.h"
#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	class FPDGameMenuInputProcessor : public IInputProcessor
	{
	public:
		explicit FPDGameMenuInputProcessor(UPDUISubsystem* InUI) : UI(InUI) {}
		virtual void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override {}
		virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent& Event) override
		{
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
			if (Owner->HandleRaidHUDKey(Event.GetKey())) return true;
			return Event.GetKey() == EKeys::Escape && Owner->OpenGameMenu();
		}
		virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication&, const FPointerEvent& Event, const FPointerEvent*) override
		{
			const auto* Player = UI.IsValid() ? UI->GetLocalPlayer() : nullptr;
			if (!Player || Event.GetUserIndex() != Player->GetControllerId() || !Player->ViewportClient ||
				!Player->ViewportClient->Viewport || !Player->ViewportClient->Viewport->HasFocus()) return false;
			return UI->HandleRaidHUDWheel(Event.GetWheelDelta());
		}
		virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent& Event) override
		{
			const auto* Player = UI.IsValid() ? UI->GetLocalPlayer() : nullptr;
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
	for (const EPDUILayer Layer : { EPDUILayer::GameMenu, EPDUILayer::Menu, EPDUILayer::Modal })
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

bool UPDUISubsystem::CanRequestGameExit(const bool bQuitApplication) const
{
	if (!IsGameplayWorld())
	{
		return false;
	}
	if (IsInStation())
	{
		// 정거장은 네트워크 코어가 저장한 뒤 개인 거점으로 보낸다. 나갈 수 있는지(방장은 전원 교환 완료)는 뷰모델이 본다.
		const UPDStationViewModel* Station = FindStationViewModel();
		return !bQuitApplication && Station && Station->CanLeaveStation();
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
	if (!bQuitApplication && !FPackageName::SearchForPackageOnDisk(GetDefault<UPDUISettings>()->MainMenuMap.ToString(), &PackageName))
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
		}
		UE_LOG(LogPDUI, Log, TEXT("Created primary layout %s for %s (net mode %d)."),
			*GetNameSafe(PrimaryLayout), *GetNameSafe(PlayerController), static_cast<int32>(PlayerController->GetNetMode()));
	}
}

void UPDUISubsystem::RestoreGameplayInput()
{
	if (!PrimaryLayout || !IsGameplayWorld()) return;
	for (const EPDUILayer Layer : { EPDUILayer::GameMenu, EPDUILayer::Menu, EPDUILayer::Modal })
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

void UPDUISubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
	ULocalPlayer* LocalPlayer = GetLocalPlayer();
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
	if (!GameState)
	{
		// 클라이언트는 GameState 복제가 늦을 수 있다.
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
		const UCommonActivatableWidget* Current = PrimaryLayout->GetLayerStack(EPDUILayer::HUD) ? PrimaryLayout->GetLayerStack(EPDUILayer::HUD)->GetActiveWidget() : nullptr;
		if (!HUDClass) HUDClass = UPDStationHUDWidget::StaticClass();
		if (!Current || !Current->IsA(HUDClass))
		{
			PushWidgetToLayer(EPDUILayer::HUD, HUDClass);
		}
		BindStationPrepInput(PlayerController);
	}
	else
	{
		TSubclassOf<UCommonActivatableWidget> HUDClass = Settings->RaidHUDClass.LoadSynchronous();
		if (!HUDClass) HUDClass = UPDRaidHUDWidget::StaticClass();
		const auto* Stack = PrimaryLayout->GetLayerStack(EPDUILayer::HUD);
		if (!Stack || !Stack->GetActiveWidget() || !Stack->GetActiveWidget()->IsA(HUDClass)) PushWidgetToLayer(EPDUILayer::HUD, HUDClass);
		if (GameState->IsA<APDRaidGameState>() && !GameState->HasMatchStarted())
		{
			TSubclassOf<UCommonActivatableWidget> LoadingClass = Settings->RaidLoadingClass.LoadSynchronous();
			if (!LoadingClass) LoadingClass = UPDRaidLoadingWidget::StaticClass();
			PushWidgetToLayer(EPDUILayer::Modal, LoadingClass);
		}
	}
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
	if (Key == Settings->AmmoListKey) { VM->ToggleAmmoList(); return true; }
	if (Key == EKeys::Escape) return VM->CancelLists();
	if (Key == EKeys::E || Key == EKeys::One || Key == EKeys::Two || Key == EKeys::Three ||
		Key == EKeys::Four || Key == EKeys::Five || Key == EKeys::Six) VM->CancelLists();
	return false;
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

bool UPDUISubsystem::IsWindowOpen() const
{
	if (!PrimaryLayout)
	{
		return false;
	}
	for (const EPDUILayer Layer : { EPDUILayer::GameMenu, EPDUILayer::Menu, EPDUILayer::Modal })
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
	// 다른 창이 열려 있으면 그 창을 먼저 닫게 둔다.
	if (!PrimaryLayout || IsWindowOpen())
	{
		return;
	}
	TSubclassOf<UCommonActivatableWidget> PrepClass = GetDefault<UPDUISettings>()->StationPrepClass.LoadSynchronous();
	PushWidgetToLayer(EPDUILayer::Menu, PrepClass ? PrepClass : TSubclassOf<UCommonActivatableWidget>(UPDStationPrepWidget::StaticClass()));
}

void UPDUISubsystem::DestroyPrimaryLayout()
{
	if (GameMenuInputProcessor && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(GameMenuInputProcessor);
	}
	GameMenuInputProcessor.Reset();
	UnbindStationPrepInput();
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
