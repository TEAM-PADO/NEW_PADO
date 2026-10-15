// Copyright PADO. All Rights Reserved.

#include "UI/Station/PDStationHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Engine/LocalPlayer.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Enum/PDUILayer.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDUISettings.h"
#include "UI/Station/PDStationExitVoteWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "UI/Raid/PDRaidHUDWidget.h"
#include "UI/Station/PDStationWidgetHelpers.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"

UPDStationHUDWidget::UPDStationHUDWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputMode = EPDUIInputMode::Game;
}

TSharedRef<SWidget> UPDStationHUDWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		const UPDUITheme& Theme = *UPDUITheme::Resolve(this);
		UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>();
		WidgetTree->RootWidget = Root;

		// HUD 레이어는 한 화면만 표시하므로 공통 전투 HUD를 정거장 화면 안에 합성한다.
		TSubclassOf<UPDRaidHUDWidget> CommonHUDClass = GetDefault<UPDUISettings>()->RaidHUDClass.LoadSynchronous();
		if (!CommonHUDClass) CommonHUDClass = UPDRaidHUDWidget::StaticClass();
		if (UPDRaidHUDWidget* CommonHUD = CreateWidget<UPDRaidHUDWidget>(GetOwningPlayer(), CommonHUDClass))
		{
			UOverlaySlot* CommonSlot = Root->AddChildToOverlay(CommonHUD);
			CommonSlot->SetHorizontalAlignment(HAlign_Fill);
			CommonSlot->SetVerticalAlignment(VAlign_Fill);
		}

		// 왼쪽 위 파티 패널
		USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>();
		PanelSize->SetWidthOverride(420.f);
		UOverlaySlot* PanelSlot = Root->AddChildToOverlay(PanelSize);
		PanelSlot->SetHorizontalAlignment(HAlign_Left);
		PanelSlot->SetVerticalAlignment(VAlign_Top);
		PanelSlot->SetPadding(FMargin(32.f));

		UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_Row"));
		Panel->SetPadding(FMargin(20.f, 16.f));
		PanelSize->AddChild(Panel);

		UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>();
		Panel->AddChild(Body);
		PDStationUI::AddText(*WidgetTree, *Body, Theme, UPDStationViewModel::Text(TEXT("Station.Title")), TEXT("Text_Header"));
		StatusText = PDStationUI::AddText(*WidgetTree, *Body, Theme, FText::GetEmpty(), TEXT("Text_Status"));
		MemberList = WidgetTree->ConstructWidget<UVerticalBox>();
		Body->AddChild(MemberList);
		PDStationUI::AddText(*WidgetTree, *Body, Theme, UPDStationViewModel::Text(TEXT("Station.Hint.OpenPrep")), TEXT("Text_Hint"), false, true);

		// 출격 진행 배너(S04 정거장 쪽)
		Banner = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_Window"));
		UOverlaySlot* BannerSlot = Root->AddChildToOverlay(Banner);
		BannerSlot->SetHorizontalAlignment(HAlign_Center);
		BannerSlot->SetVerticalAlignment(VAlign_Top);
		BannerSlot->SetPadding(FMargin(0.f, 140.f, 0.f, 0.f));
		UVerticalBox* BannerBody = WidgetTree->ConstructWidget<UVerticalBox>();
		Banner->SetContent(BannerBody);
		BannerText = PDStationUI::AddText(*WidgetTree, *BannerBody, Theme, FText::GetEmpty(), TEXT("Text_Title"), true);
		Banner->SetVisibility(ESlateVisibility::Collapsed);
	}
	return Super::RebuildWidget();
}

void UPDStationHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			ViewModel = UI->FindOrCreateViewModel<UPDStationViewModel>();
		}
	}
	if (ViewModel)
	{
		ViewChangedHandle = ViewModel->OnStationViewChanged.AddUObject(this, &ThisClass::Refresh);
	}
	Refresh();
}

void UPDStationHUDWidget::NativeDestruct()
{
	if (ViewModel)
	{
		ViewModel->OnStationViewChanged.Remove(ViewChangedHandle);
	}
	ViewChangedHandle.Reset();
	Super::NativeDestruct();
}

void UPDStationHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// 투표 남은 시간은 서버 시각으로 줄어들어 변경 알림이 없다. 투표 중에만 상태 줄을 다시 쓴다.
	CountdownRemaining -= InDeltaTime;
	if (ViewModel && StatusText && CountdownRemaining <= 0.f && ViewModel->IsExitVoteActive())
	{
		CountdownRemaining = .25f;
		StatusText->SetText(ViewModel->GetStatusText());
	}
}

void UPDStationHUDWidget::OpenExitVoteOnce()
{
	if (!ViewModel || !ViewModel->IsExitVoteActive() || ViewModel->IsLocalLeaving() || ViewModel->GetExitVoteId() == PromptedExitVoteId)
	{
		return;
	}
	PromptedExitVoteId = ViewModel->GetExitVoteId();
	ULocalPlayer* Player = GetOwningLocalPlayer();
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	const UPDPrimaryLayoutWidget* Layout = UI ? UI->GetPrimaryLayout() : nullptr;
	const UCommonActivatableWidgetStack* Menus = Layout ? Layout->GetLayerStack(EPDUILayer::Menu) : nullptr;
	if (UI && !(Menus && Cast<UPDStationExitVoteWidget>(Menus->GetActiveWidget())))
	{
		UI->PushWidgetToLayer(EPDUILayer::Menu, UPDStationExitVoteWidget::StaticClass());
	}
}

void UPDStationHUDWidget::Refresh()
{
	if (!ViewModel || !StatusText || !MemberList)
	{
		return;
	}

	const UPDUITheme& Theme = *UPDUITheme::Resolve(this);
	StatusText->SetText(ViewModel->GetStatusText());
	PDStationUI::FillMembers(*WidgetTree, *MemberList, Theme, ViewModel->GetMembers(), ViewModel->IsExitVoteActive());
	OpenExitVoteOnce();

	const EPDStationPhase Phase = ViewModel->GetPhase();
	const bool bShowBanner = ViewModel->IsInStation() &&
		(Phase == EPDStationPhase::Starting || Phase == EPDStationPhase::TravellingToRaid);
	if (Banner && BannerText)
	{
		BannerText->SetText(ViewModel->GetStatusText());
		Banner->SetVisibility(bShowBanner ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}
