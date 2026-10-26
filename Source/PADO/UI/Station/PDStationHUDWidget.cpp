// Copyright PADO. All Rights Reserved.

#include "UI/Station/PDStationHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ScaleBox.h"
#include "Engine/Texture2D.h"
#include "UObject/ConstructorHelpers.h"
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
	static ConstructorHelpers::FObjectFinder<UTexture2D> Atlas(TEXT("/Game/PADO/UI/Station/T_StationPrepAtlas.T_StationPrepAtlas"));
	if (Atlas.Succeeded()) RegionAtlas=Atlas.Object;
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
		if (UPDRaidHUDWidget* CommonHUD = GetOwningPlayer()?CreateWidget<UPDRaidHUDWidget>(GetOwningPlayer(), CommonHUDClass):nullptr)
		{
			UOverlaySlot* CommonSlot = Root->AddChildToOverlay(CommonHUD);
			CommonSlot->SetHorizontalAlignment(HAlign_Fill);
			CommonSlot->SetVerticalAlignment(VAlign_Fill);
		}

		// 선택된 레이드와 출격 준비를 한 패널에 모은다. 공통 전투 HUD 배치는 유지한다.
		auto* MapSize=WidgetTree->ConstructWidget<USizeBox>(); MapSize->SetWidthOverride(320.f);
		auto* MapSlot=Root->AddChildToOverlay(MapSize); MapSlot->SetHorizontalAlignment(HAlign_Right); MapSlot->SetVerticalAlignment(VAlign_Top);
		MapSlot->SetPadding(FMargin(32.f,112.f,32.f,0.f));
		auto* MapPanel=WidgetTree->ConstructWidget<UBorder>(); MapPanel->SetPadding(FMargin(16.f)); MapPanel->SetBrushColor(Theme.Panel); MapSize->SetContent(MapPanel);
		auto* MapBody=WidgetTree->ConstructWidget<UVerticalBox>(); MapPanel->SetContent(MapBody);
		PDStationUI::AddText(*WidgetTree,*MapBody,Theme,UPDStationViewModel::Text(TEXT("Station.Region.Title")),TEXT("Text_RegionTitle"),false,true);
		RegionImageSize=WidgetTree->ConstructWidget<USizeBox>();
		RegionImageSize->SetHeightOverride(144.f); RegionImageSize->SetClipping(EWidgetClipping::ClipToBounds);
		MapBody->AddChildToVerticalBox(RegionImageSize)->SetPadding(FMargin(0,0,0,8));
		auto* ImageScale=WidgetTree->ConstructWidget<UScaleBox>(); ImageScale->SetStretch(EStretch::ScaleToFill); RegionImageSize->SetContent(ImageScale);
		RegionImage=WidgetTree->ConstructWidget<UImage>(); ImageScale->SetContent(RegionImage);
		RegionNameText=PDStationUI::AddText(*WidgetTree,*MapBody,Theme,FText::GetEmpty(),TEXT("Text_RegionName"));
		RegionNameText->SetAutoWrapText(false); RegionNameText->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		StatusText = PDStationUI::AddText(*WidgetTree, *MapBody, Theme, FText::GetEmpty(), TEXT("Text_Status"));
		MemberList = WidgetTree->ConstructWidget<UVerticalBox>();
		MapBody->AddChild(MemberList);
		ReadyHintText=PDStationUI::AddText(*WidgetTree,*MapBody,Theme,FText::GetEmpty(),TEXT("Text_Hint"),false,true);
		NoticeText=PDStationUI::AddText(*WidgetTree,*MapBody,Theme,FText::GetEmpty(),TEXT("Text_Notice"),false,true);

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
	const FName SelectedRegionId=ViewModel->GetSelectedRegionId();
	const auto* Region=ViewModel->IsInStation()?ViewModel->GetRegions().FindByPredicate([SelectedRegionId](const auto& Entry){return !SelectedRegionId.IsNone() && Entry.Id==SelectedRegionId;}):nullptr;
	if (RegionNameText)
	{
		const FText Name=Region?Region->Name:UPDStationViewModel::Text(TEXT("Station.Region.Waiting"));
		RegionNameText->SetText(Name); RegionNameText->SetToolTipText(Name);
	}
	if (RegionImage && RegionImageSize)
	{
		FSlateBrush Brush;
		Brush.DrawAs=ESlateBrushDrawType::NoDrawType;
		if (Region) Brush=PDStationUI::RegionThumbnail(*Region);
		RegionImage->SetBrush(Brush);
		RegionImageSize->SetVisibility(Brush.GetResourceObject()?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
	}
	// 평상시에는 인원만 간결하게 표시하고 조작은 아래 역할별 안내에서 설명한다.
	const bool bShowReadyCount=ViewModel->IsInStation() && ViewModel->GetPhase()==EPDStationPhase::StationOpen
		&& !ViewModel->IsExitVoteActive() && !ViewModel->IsDepartureWaiting();
	StatusText->SetText(bShowReadyCount
		? FText::Format(UPDStationViewModel::Text(TEXT("Station.Team.Count")),FText::AsNumber(ViewModel->GetMembers().Num()),FText::AsNumber(ViewModel->GetReadyCount()))
		: ViewModel->GetStatusText());
	if (ReadyHintText) ReadyHintText->SetText(UPDStationViewModel::Text(ViewModel->IsLocalHost()?TEXT("Station.Hint.HostDoor"):ViewModel->IsLocalReady()?TEXT("Station.Hint.Unready"):TEXT("Station.Hint.Ready")));
	if (NoticeText)
	{
		NoticeText->SetText(ViewModel->GetNoticeText());
		NoticeText->SetVisibility(ViewModel->GetNoticeText().IsEmpty()?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
	}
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
