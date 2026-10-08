// Copyright PADO. All Rights Reserved.

#include "UI/Raid/PDRaidLoadingWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/VerticalBox.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Station/PDStationWidgetHelpers.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"

namespace PDRaidLoadingWidget
{
	constexpr float RetryInterval = 0.25f;
	constexpr int32 MaxRetries = 40;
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
		PDStationUI::AddText(*WidgetTree, *Body, Theme, UPDStationViewModel::Text(TEXT("Raid.Loading.Waiting")), TEXT("Text_Status"));
		PDStationUI::AddText(*WidgetTree, *Body, Theme, UPDStationViewModel::Text(TEXT("Raid.Loading.Hint")), TEXT("Text_Hint"), false, true);
	}
	return Super::RebuildWidget();
}

void UPDRaidLoadingWidget::NativeConstruct()
{
	Super::NativeConstruct();
	RetryCount = 0;
	BindToRaidState();
}

void UPDRaidLoadingWidget::NativeDestruct()
{
	if (APDRaidGameState* State = RaidState.Get())
	{
		State->OnRaidStateChanged.RemoveDynamic(this, &ThisClass::HandleRaidStateChanged);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RetryHandle);
	}
	RaidState.Reset();
	Super::NativeDestruct();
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
	}
}
