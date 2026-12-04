#include "UI/PDUISubsystem.h"

#include "Camera/PlayerCameraManager.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "UI/Common/PDUIAudio.h"
#include "UI/Ending/PDEndingWidget.h"
#include "UI/Loading/PDLoadingScreenSubsystem.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/PDUILog.h"
#include "UI/PDUISettings.h"
#include "UI/Raid/PDRaidDeathCameraModifier.h"
#include "UI/Raid/PDRaidEndWidget.h"
#include "UI/Raid/PDRaidHUDWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"

namespace
{
	void WithoutStackTransition(UCommonActivatableWidgetStack& Stack, TFunctionRef<void()> Action)
	{
		const float Duration = Stack.GetTransitionDuration();
		Stack.SetTransitionDuration(0.f);
		Action();
		Stack.SetTransitionDuration(Duration);
	}

	bool HasRemainingPlayers(const APDRaidGameState& State)
	{
		return State.GetRaidParticipants().ContainsByPredicate([](const FPDRaidParticipant& Participant)
		{
			return Participant.IsUnresolved();
		});
	}
}

void UPDUISubsystem::PresentRaidResult(bool bExtracted, bool bPartyResolved)
{
	UWorld* World = GetWorld();
	APDRaidGameState* State = World ? World->GetGameState<APDRaidGameState>() : nullptr;
	UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	UPDLoadingScreenSubsystem* Loading = Instance ? Instance->GetSubsystem<UPDLoadingScreenSubsystem>() : nullptr;
	if (!State || !Loading || !Loading->RememberRaidResult(World, bExtracted) || Loading->IsShowingRaidReturn())
	{
		return;
	}
	RaidEndState = State;
	bRaidEndExtracted = bExtracted;
	bRaidEndFinisher = bPartyResolved;
	RaidEndStage = ERaidEndStage::Moment;
	State->OnRaidParticipantsChanged.AddUniqueDynamic(this, &ThisClass::RefreshRaidEndPresentation);
	HoldRaidEndCamera();

	if (PrimaryLayout)
	{
		for (const EPDUILayer Layer : {EPDUILayer::GameMenu, EPDUILayer::Menu, EPDUILayer::Overlay, EPDUILayer::Modal})
		{
			if (auto* Stack = PrimaryLayout->GetLayerStack(Layer))
			{
				WithoutStackTransition(*Stack, [Stack] { Stack->ClearWidgets(); });
			}
		}
		if (auto* HUD = PrimaryLayout->GetLayerStack(EPDUILayer::HUD))
		{
			if (auto* RaidHUD = Cast<UPDRaidHUDWidget>(HUD->GetActiveWidget()))
			{
				WithoutStackTransition(*HUD, [this, RaidHUD] { RemoveWidget(RaidHUD); });
			}
		}
	}
	if (bExtracted) PDUIAudio::Spawn(World, EPDUIFeedbackSound::ExtractionSuccess, true);
	const float HoldSeconds = GetDefault<UPDUISettings>()->RaidEndSceneHoldSeconds;
	if (HoldSeconds > 0.f)
	{
		World->GetTimerManager().SetTimer(RaidEndSceneTimer, FTimerDelegate::CreateWeakLambda(this, [this]
		{
			RaidEndSceneTimer.Invalidate();
			RefreshRaidEndPresentation();
		}), HoldSeconds, false);
	}
	else
	{
		RefreshRaidEndPresentation();
	}
}

void UPDUISubsystem::RefreshRaidEndPresentation()
{
	const APDRaidGameState* State = RaidEndState.Get();
	if (!State || RaidEndStage == ERaidEndStage::None || State->GetWorld() != GetWorld()) return;
	if (RaidEndStage == ERaidEndStage::Moment && State->GetWorldTimerManager().IsTimerActive(RaidEndSceneTimer)) return;

	const FPDRaidDebriefGate& Gate = State->GetRaidDebriefGate();
	if (bRaidEndFinisher || Gate.bReleased)
	{
		SetRaidEndStage(ERaidEndStage::Debrief);
	}
	else if (!HasRemainingPlayers(*State) && !State->GetRaidParticipants().IsEmpty())
	{
		SetRaidEndStage(ERaidEndStage::Waiting);
	}
	else if (RaidEndStage == ERaidEndStage::Moment)
	{
		SetRaidEndStage(ERaidEndStage::Outcome);
	}
	if (UPDRaidEndWidget* Widget = RaidEndScreen.Get()) Widget->RefreshParty();
}

void UPDUISubsystem::StartRaidSpectating()
{
	if (RaidEndStage != ERaidEndStage::Outcome) return;
	SetRaidEndStage(ERaidEndStage::Spectating);
	RefreshRaidEndPresentation();
}

bool UPDUISubsystem::CanSwitchRaidSpectatorTarget() const
{
	return RaidEndStage == ERaidEndStage::Spectating || RaidEndStage == ERaidEndStage::None;
}

void UPDUISubsystem::HoldRaidSpectatorView()
{
	if (RaidEndStage == ERaidEndStage::Spectating || RaidEndStage == ERaidEndStage::Waiting)
	{
		HoldRaidEndCamera();
	}
}

void UPDUISubsystem::SetRaidEndStage(ERaidEndStage Stage)
{
	if (Stage == RaidEndStage) return;
	const ERaidEndStage Previous = RaidEndStage;
	RaidEndStage = Stage;
	if (Stage == ERaidEndStage::Spectating) ReleaseRaidEndCamera();
	if (Stage == ERaidEndStage::Waiting || Stage == ERaidEndStage::Debrief) HoldRaidEndCamera();
	// Waiting is a status change on the same spectator HUD.
	if (Stage == ERaidEndStage::Waiting && Previous == ERaidEndStage::Spectating && RaidEndScreen.IsValid()) return;
	if (UPDRaidEndWidget* Widget = RaidEndScreen.Get())
	{
		RaidEndScreen.Reset();
		if (auto* Stack = PrimaryLayout ? PrimaryLayout->GetLayerStack(Previous == ERaidEndStage::Spectating
			|| Previous == ERaidEndStage::Waiting ? EPDUILayer::HUD : EPDUILayer::Modal) : nullptr)
		{
			WithoutStackTransition(*Stack, [this, Widget] { RemoveWidget(Widget); });
		}
	}
	ShowRaidEndScreen(Stage == ERaidEndStage::Outcome ? EPDRaidEndScreen::Outcome
		: Stage == ERaidEndStage::Debrief ? EPDRaidEndScreen::Debrief : EPDRaidEndScreen::Spectator);
}

void UPDUISubsystem::ShowRaidEndScreen(EPDRaidEndScreen Screen)
{
	const UPDUISettings* Settings = GetDefault<UPDUISettings>();
	const bool bSpectator = Screen == EPDRaidEndScreen::Spectator;
	const auto& ClassRef = bSpectator ? Settings->RaidSpectatorClass
		: Screen == EPDRaidEndScreen::Outcome ? Settings->RaidOutcomeClass : Settings->RaidDebriefClass;
	auto* Stack = PrimaryLayout ? PrimaryLayout->GetLayerStack(bSpectator ? EPDUILayer::HUD : EPDUILayer::Modal) : nullptr;
	const APDRaidGameState* State = RaidEndState.Get();
	if (!Stack || !State) return;
	if (const auto Class = ClassRef.LoadSynchronous())
	{
		WithoutStackTransition(*Stack, [this, Stack, Class, State, Screen]
		{
			RaidEndScreen = Stack->AddWidget<UPDRaidEndWidget>(Class, [this, State, Screen](UPDRaidEndWidget& Widget)
			{
				Widget.Setup(Screen, State->GetRaidId(), bRaidEndExtracted);
			});
		});
	}
	else
	{
		UE_LOG(LogPDUI, Error, TEXT("Raid end widget is missing: %s"), *ClassRef.ToString());
	}
}

void UPDUISubsystem::HoldRaidEndCamera()
{
	if (RaidEndCamera.IsValid()) return;
	APlayerController* Controller = GetLocalPlayer()->GetPlayerController(GetWorld());
	APlayerCameraManager* Camera = Controller ? Controller->PlayerCameraManager.Get() : nullptr;
	if (Camera)
	{
		RaidEndCamera = Cast<UPDRaidDeathCameraModifier>(Camera->AddNewCameraModifier(UPDRaidDeathCameraModifier::StaticClass()));
		if (auto* Modifier = RaidEndCamera.Get()) Modifier->HoldLastView(false);
	}
}

void UPDUISubsystem::ReleaseRaidEndCamera()
{
	if (auto* Modifier = RaidEndCamera.Get()) Modifier->ReleaseView();
	RaidEndCamera.Reset();
}

void UPDUISubsystem::ResetRaidEndPresentation()
{
	if (APDRaidGameState* State = RaidEndState.Get())
	{
		State->OnRaidParticipantsChanged.RemoveDynamic(this, &ThisClass::RefreshRaidEndPresentation);
		State->GetWorldTimerManager().ClearTimer(RaidEndSceneTimer);
	}
	RaidEndSceneTimer.Invalidate();
	RaidEndState.Reset();
	RaidEndStage = ERaidEndStage::None;
	ReleaseRaidEndCamera();
	if (UPDRaidEndWidget* Widget = RaidEndScreen.Get())
	{
		RaidEndScreen.Reset();
		RemoveWidget(Widget);
	}
}

UPDEndingWidget* UPDUISubsystem::PresentRaidEnding()
{
	ResetRaidEndPresentation();
	if (!PrimaryLayout)
	{
		UE_LOG(LogPDUI, Error, TEXT("PD.Ending: primary layout is missing; ending screen not shown"));
		return nullptr;
	}
	for (const EPDUILayer Layer : {EPDUILayer::GameMenu, EPDUILayer::Menu, EPDUILayer::Overlay, EPDUILayer::Modal})
	{
		if (auto* Stack = PrimaryLayout->GetLayerStack(Layer))
		{
			WithoutStackTransition(*Stack, [Stack] { Stack->ClearWidgets(); });
		}
	}
	auto* Stack = PrimaryLayout->GetLayerStack(EPDUILayer::Modal);
	if (!Stack) return nullptr;
	/** 화면 디자인은 WBP_Ending이 맡는다. 불러오지 못하면 C++ 기본 화면으로 띄운다. */
	static const TCHAR* EndingWidgetPath = TEXT("/Game/PADO/UI/Ending/WBP_Ending.WBP_Ending_C");
	TSubclassOf<UPDEndingWidget> WidgetClass = LoadClass<UPDEndingWidget>(nullptr, EndingWidgetPath);
	if (!WidgetClass)
	{
		UE_LOG(LogPDUI, Warning, TEXT("PD.Ending: %s could not be loaded; using the native fallback screen"), EndingWidgetPath);
		WidgetClass = UPDEndingWidget::StaticClass();
	}
	UPDEndingWidget* Widget = nullptr;
	WithoutStackTransition(*Stack, [Stack, &Widget, WidgetClass] { Widget = Stack->AddWidget<UPDEndingWidget>(WidgetClass); });
	ActiveRaidEnding = Widget;
	return Widget;
}
