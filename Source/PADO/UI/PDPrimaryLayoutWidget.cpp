#include "UI/PDPrimaryLayoutWidget.h"

#include "CommonActivatableWidget.h"
#include "Input/CommonUIActionRouterBase.h"
#include "UI/PDActivatableWidget.h"
#include "UI/PDUILog.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"

void UPDPrimaryLayoutWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (const auto* Player = GetOwningLocalPlayer())
	{
		ServiceRequests = Player->GetSubsystem<UPDServiceRequestSubsystem>();
		if (ServiceRequests.IsValid()) ServiceRequests->OnServiceRequestComplete.AddUniqueDynamic(this, &ThisClass::HandleServiceFeedback);
	}
}

void UPDPrimaryLayoutWidget::NativeDestruct()
{
	if (ServiceRequests.IsValid()) ServiceRequests->OnServiceRequestComplete.RemoveDynamic(this, &ThisClass::HandleServiceFeedback);
	ServiceRequests.Reset();
	Super::NativeDestruct();
}

void UPDPrimaryLayoutWidget::HandleServiceFeedback(const FPDServiceResult& Result)
{
	// The existing request subsystem emits accepted results once and filters retries/duplicates.
	if (!Result.IsSuccess() || Result.RequestId <= 0 || QuestSoundVolume <= 0.f) return;
	USoundBase* Sound = Result.Service == EPDServiceType::QuestAccept ? QuestAcceptSound.Get()
		: Result.Service == EPDServiceType::QuestSubmit ? QuestCompleteSound.Get() : nullptr;
	if (Sound) UGameplayStatics::PlaySound2D(this, Sound, QuestSoundVolume);
}

UCommonActivatableWidget* UPDPrimaryLayoutWidget::PushWidgetToLayer(EPDUILayer Layer, TSubclassOf<UCommonActivatableWidget> WidgetClass)
{
	UCommonActivatableWidgetStack* LayerStack = GetLayerStack(Layer);
	if (!LayerStack || !WidgetClass)
	{
		UE_LOG(LogPDUI, Warning, TEXT("Cannot push %s to layer %s."), *GetNameSafe(WidgetClass), *UEnum::GetValueAsString(Layer));
		return nullptr;
	}

	return LayerStack->AddWidget<UCommonActivatableWidget>(WidgetClass);
}

void UPDPrimaryLayoutWidget::RemoveWidget(UCommonActivatableWidget* Widget)
{
	if (!Widget)
	{
		return;
	}

	for (UCommonActivatableWidgetStack* LayerStack : GetLayerStacks())
	{
		// Removing from a stack that does not hold the widget would release it from the wrong pool.
		if (LayerStack->GetWidgetList().Contains(Widget))
		{
			LayerStack->RemoveWidget(*Widget);
			return;
		}
	}
}

UCommonActivatableWidgetStack* UPDPrimaryLayoutWidget::GetLayerStack(EPDUILayer Layer) const
{
	switch (Layer)
	{
	case EPDUILayer::HUD:
		return HUDLayer;
	case EPDUILayer::GameMenu:
		return GameMenuLayer;
	case EPDUILayer::Menu:
		return MenuLayer;
	case EPDUILayer::Modal:
		return ModalLayer;
	default:
		return nullptr;
	}
}

void UPDPrimaryLayoutWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	for (UCommonActivatableWidgetStack* LayerStack : GetLayerStacks())
	{
		LayerStack->OnDisplayedWidgetChanged().AddUObject(this, &ThisClass::HandleDisplayedWidgetChanged);
	}
}

void UPDPrimaryLayoutWidget::HandleDisplayedWidgetChanged(UCommonActivatableWidget* DisplayedWidget)
{
	if (DisplayedWidget)
	{
		bAnyLayerDisplayed = true;
		return;
	}

	for (const UCommonActivatableWidgetStack* LayerStack : GetLayerStacks())
	{
		if (LayerStack->GetActiveWidget())
		{
			return;
		}
	}

	// Stacks also report "nothing displayed" while the layout is built; leave input alone until a screen was shown.
	if (!bAnyLayerDisplayed)
	{
		return;
	}
	bAnyLayerDisplayed = false;

	if (UCommonUIActionRouterBase* ActionRouter = UCommonUIActionRouterBase::Get(*this))
	{
		UE_LOG(LogPDUI, Log, TEXT("All UI layers are empty; restoring game input."));
		// Same capture mode the engine uses before any UI is shown.
		ActionRouter->SetActiveUIInputConfig(
			UPDActivatableWidget::MakeInputConfig(EPDUIInputMode::Game, EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown), this);
	}
}

TArray<UCommonActivatableWidgetStack*, TInlineAllocator<4>> UPDPrimaryLayoutWidget::GetLayerStacks() const
{
	TArray<UCommonActivatableWidgetStack*, TInlineAllocator<4>> LayerStacks;
	for (UCommonActivatableWidgetStack* LayerStack : { HUDLayer.Get(), GameMenuLayer.Get(), MenuLayer.Get(), ModalLayer.Get() })
	{
		if (LayerStack)
		{
			LayerStacks.Add(LayerStack);
		}
	}
	return LayerStacks;
}
