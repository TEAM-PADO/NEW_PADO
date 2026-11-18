#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/PDUISettings.h"
#include "UI/Settings/Widget/PDSettingsScreenWidget.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/Common/PDUIAudio.h"

#include "CommonActivatableWidget.h"
#include "Input/CommonUIActionRouterBase.h"
#include "UI/PDActivatableWidget.h"
#include "UI/PDUILog.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/Journal/PDQuestFeedbackWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"

TSharedRef<SWidget> UPDPrimaryLayoutWidget::RebuildWidget()
{
	if (GetOwningPlayer() && WidgetTree && !GetWidgetFromName(TEXT("QuestFeedback")))
	{
		auto* Canvas=Cast<UCanvasPanel>(WidgetTree->RootWidget);
		if (!Canvas)
		{
			UWidget* Previous=WidgetTree->RootWidget;
			Canvas=WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(),TEXT("QuestFeedbackCanvas"));
			WidgetTree->RootWidget=Canvas;
			if (Previous) {auto* PreviousSlot=Canvas->AddChildToCanvas(Previous);PreviousSlot->SetAnchors(FAnchors(0,0,1,1));PreviousSlot->SetOffsets(FMargin(0));}
		}
		if (auto* Feedback=CreateWidget<UPDQuestFeedbackWidget>(GetOwningPlayer(),UPDQuestFeedbackWidget::StaticClass(),TEXT("QuestFeedback")))
		{
			auto* FeedbackSlot=Canvas->AddChildToCanvas(Feedback);FeedbackSlot->SetAnchors(FAnchors(0,0,1,1));FeedbackSlot->SetOffsets(FMargin(0));FeedbackSlot->SetZOrder(100);
		}
	}
	return Super::RebuildWidget();
}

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
	SoundedWindows.Reset();
	Super::NativeDestruct();
}

void UPDPrimaryLayoutWidget::HandleServiceFeedback(const FPDServiceResult& Result)
{
	// The existing request subsystem emits accepted results once and filters retries/duplicates.
	if (Result.RequestId <= 0 || Result.Service == EPDServiceType::None || Result.Service == EPDServiceType::SaveRetry) return;
	if (Result.Code == EPDServiceResultCode::Pending || Result.Code == EPDServiceResultCode::Duplicate
		|| Result.Code == EPDServiceResultCode::Busy || Result.Code == EPDServiceResultCode::TimedOut) return;

	if (!Result.IsSuccess())
	{
		PDUIAudio::Play(this, EPDUIFeedbackSound::ActionFailure);
		return;
	}

	if (Result.Service == EPDServiceType::QuestAccept || Result.Service == EPDServiceType::QuestSubmit)
	{
		USoundBase* Sound = Result.Service == EPDServiceType::QuestAccept ? QuestAcceptSound.Get() : QuestCompleteSound.Get();
		if (Sound && QuestSoundVolume > 0.f) UGameplayStatics::PlaySound2D(this, Sound, QuestSoundVolume);
		return;
	}
	PDUIAudio::Play(this, EPDUIFeedbackSound::ActionSuccess);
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
	case EPDUILayer::Overlay:
		return OverlayLayer;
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
	const auto Layers = GetLayerStacks();
	bool bWindowClosed = false;
	for (auto It = SoundedWindows.CreateIterator(); It; ++It)
	{
		const UCommonActivatableWidget* Window = It->Get();
		if (Window && Layers.ContainsByPredicate([Window](const UCommonActivatableWidgetStack* Stack)
			{ return Stack->GetWidgetList().Contains(Window); })) continue;
		It.RemoveCurrent();
		bWindowClosed = true;
	}

	if (IsInViewport())
	{
		if (bWindowClosed) PDUIAudio::Play(this, EPDUIFeedbackSound::Window, .88f);
		if (DisplayedWidget && (DisplayedWidget->IsA<UPDMapScreenWidget>()
			|| DisplayedWidget->IsA<UPDSettingsScreenWidget>() || DisplayedWidget->IsA<UPDNPCTradeWidget>()))
		{
			if (!SoundedWindows.Contains(DisplayedWidget))
			{
				SoundedWindows.Add(DisplayedWidget);
				PDUIAudio::Play(this, EPDUIFeedbackSound::Window);
			}
		}
	}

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

TArray<UCommonActivatableWidgetStack*, TInlineAllocator<5>> UPDPrimaryLayoutWidget::GetLayerStacks() const
{
	TArray<UCommonActivatableWidgetStack*, TInlineAllocator<5>> LayerStacks;
	for (UCommonActivatableWidgetStack* LayerStack : { HUDLayer.Get(), GameMenuLayer.Get(), MenuLayer.Get(), OverlayLayer.Get(), ModalLayer.Get() })
	{
		if (LayerStack)
		{
			LayerStacks.Add(LayerStack);
		}
	}
	return LayerStacks;
}
