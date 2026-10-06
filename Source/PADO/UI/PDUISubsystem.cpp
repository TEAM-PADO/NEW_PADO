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

void UPDUISubsystem::Deinitialize()
{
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
		const UPDUISettings* Settings = GetDefault<UPDUISettings>();
		if (PlayerController->GetWorld() &&
			PlayerController->GetWorld()->GetMapName().EndsWith(Settings->MainMenuMap.ToString()))
		{
			PushWidgetToLayer(EPDUILayer::Menu, Settings->MainMenuClass.LoadSynchronous());
		}
		UE_LOG(LogPDUI, Log, TEXT("Created primary layout %s for %s (net mode %d)."),
			*GetNameSafe(PrimaryLayout), *GetNameSafe(PlayerController), static_cast<int32>(PlayerController->GetNetMode()));
	}
}

void UPDUISubsystem::DestroyPrimaryLayout()
{
	if (PrimaryLayout)
	{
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
