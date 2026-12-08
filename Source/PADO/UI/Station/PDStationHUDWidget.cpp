// Copyright PADO. All Rights Reserved.

#include "UI/Station/PDStationHUDWidget.h"
#include "Components/AudioComponent.h"
#include "Camera/CameraActor.h"
#include "GameFramework/PlayerController.h"
#include "UI/Common/PDUIAudio.h"

#include "Blueprint/WidgetTree.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "Components/NamedSlot.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TimerManager.h"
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
#include "NPC/Service/PDServiceComponent.h"
#include "Inventory/PDInventoryComponent.h"

UPDStationHUDWidget::UPDStationHUDWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputMode = EPDUIInputMode::Game;
	static ConstructorHelpers::FObjectFinder<UTexture2D> Atlas(TEXT("/Game/PADO/UI/Station/T_StationPrepAtlas.T_StationPrepAtlas"));
	if (Atlas.Succeeded()) RegionAtlas=Atlas.Object;
}

TSharedRef<SWidget> UPDStationHUDWidget::RebuildWidget()
{
	PDUIAuthored::Install(*this,TEXT("/Game/PADO/UI/Station/WBP_StationHUD.WBP_StationHUD_C"));
#define PD_STATION_BIND(Name,Type) Name=PDUIAuthored::Find<Type>(*this,TEXT(#Name))
	PD_STATION_BIND(StatusText,UCommonTextBlock);
	PD_STATION_BIND(ReadyHintText,UCommonTextBlock);
	PD_STATION_BIND(NoticeText,UCommonTextBlock);
	PD_STATION_BIND(RegionNameText,UCommonTextBlock);
	PD_STATION_BIND(RegionImage,UImage);
	PD_STATION_BIND(RegionImageSize,USizeBox);
	PD_STATION_BIND(MemberList,UVerticalBox);
	PD_STATION_BIND(MemberTemplate,UCommonTextBlock);
	PD_STATION_BIND(Banner,UBorder);
	PD_STATION_BIND(BannerText,UCommonTextBlock);
	PD_STATION_BIND(ReadySegmentList,UHorizontalBox);
	PD_STATION_BIND(ReadySegmentTemplate,UWidget);
	ReadySegments.Reset();
#undef PD_STATION_BIND
	// Keep the existing configurable common HUD class; its layout slot belongs to this WBP.
	auto* Common=GetWidgetFromName(TEXT("CommonHUD"));
	const auto Configured=GetDefault<UPDUISettings>()->RaidHUDClass.LoadSynchronous();
	if (Configured && Common && !Common->IsA(Configured))
		if (auto* SlotHost=PDUIAuthored::Find<UNamedSlot>(*this,TEXT("CommonHUDSlot")))
			SlotHost->SetContent(CreateWidget<UCommonActivatableWidget>(this,Configured));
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
	InitializeMenuHub();
	Refresh();
}

void UPDStationHUDWidget::NativeDestruct()
{
	if (auto* Controller = MenuCameraController.Get())
		Controller->bAutoManageActiveCameraTarget = bPreviousAutoManageCamera;
	MenuCameraController.Reset();
	if (auto* Service = MenuServices.Get()) Service->OnRuntimeChanged.Remove(MenuServiceChangedHandle);
	MenuServiceChangedHandle.Reset();
	MenuServices.Reset();
	if (auto* Inventory = QuestInventory.Get()) Inventory->OnInventoryChanged.RemoveDynamic(this, &ThisClass::HandleQuestInventoryChanged);
	QuestInventory.Reset();
	if (auto* Camera = HomePresentationCamera.Get()) Camera->Destroy();
	HomePresentationCamera.Reset();
	MenuCamera.Reset();
	bMenuCameraEstablished = false;
	if (ViewModel)
	{
		ViewModel->OnStationViewChanged.Remove(ViewChangedHandle);
	}
	ViewChangedHandle.Reset();
	if (UAudioComponent* Audio = VoteAudio.Get()) Audio->Stop();
	VoteAudio.Reset();
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(HostReadyBannerTimer);
	bWasHostUnready = false;
	Super::NativeDestruct();
}

void UPDStationHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	EstablishMenuCamera();
	UpdateTraderMarkers(MyGeometry);
	UpdatePlayerNames(MyGeometry);
	// Bind once when late PlayerState replication supplies the local inventory.
	if (MenuCamera.IsValid() && !QuestInventory.IsValid() && BindQuestInventory()) RefreshQuestNotifications();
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
	const auto* Region = ViewModel->IsInStation() ? ViewModel->GetSelectedRegion() : nullptr;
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
	StatusText->SetText(bShowReadyCount ? MakeReadyWaitingText() : ViewModel->GetStatusText());
	RefreshReadySegments();
	if (ReadyHintText) ReadyHintText->SetText(UPDStationViewModel::Text(ViewModel->IsLocalHost()?TEXT("Station.Hint.HostDoor"):ViewModel->IsLocalReady()?TEXT("Station.Hint.Unready"):TEXT("Station.Hint.Ready")));
	if (NoticeText)
	{
		NoticeText->SetText(ViewModel->GetNoticeText());
		NoticeText->SetVisibility(ViewModel->GetNoticeText().IsEmpty()?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
	}
	PDStationUI::FillMembers(*this,*MemberList,Theme,ViewModel->GetMembers(),MemberTemplate,ViewModel->IsExitVoteActive(),MemberRowClass);
	OpenExitVoteOnce();

	const EPDStationPhase Phase = ViewModel->GetPhase();
	const bool bTravellingToRaid = ViewModel->IsInStation() && Phase == EPDStationPhase::TravellingToRaid;
	if (bTravellingToRaid && !bDepartureAudioPlayed)
	{
		PDUIAudio::Spawn(this, EPDUIFeedbackSound::Deployment, true);
	}
	bDepartureAudioPlayed = bTravellingToRaid;
	RefreshVoteAudio();
	RefreshBanner();
	RefreshMenuHub();
}

FText UPDStationHUDWidget::MakeReadyWaitingText() const
{
	// 누가 준비했는지는 멤버 줄의 체크가 보여 주므로, 여기서는 아직 남은 사람만 이름으로 알려 준다.
	TArray<FText> Pending;
	for (const FPDStationMemberView& Member : ViewModel->GetMembers())
		if (!Member.bReady && !Member.bLeaving) Pending.Add(Member.Name);
	if (Pending.IsEmpty())
		return UPDStationViewModel::Text(ViewModel->IsLocalHost() ? TEXT("Station.Status.AllReadyHost") : TEXT("Station.Status.AllReady"));
	return FText::Format(NSLOCTEXT("PDStation", "ReadyWaitingNames", "{0} 님이 준비하면 출격할 수 있어요"),
		FText::Join(NSLOCTEXT("PDStation", "ReadyWaitingSeparator", ", "), Pending));
}

void UPDStationHUDWidget::RefreshReadySegments()
{
	if (!ReadySegmentList || !ReadySegmentTemplate) return;
	const auto& Members = ViewModel->GetMembers();
	if (!ViewModel->IsInStation() || Members.IsEmpty())
	{
		ReadySegmentList->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	ReadySegmentList->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	// 칸 모양은 WBP의 ReadySegmentTemplate이 정하고, 코드는 멤버 수만큼 복제해 켜고 끄기만 한다.
	while (ReadySegments.Num() > Members.Num()) ReadySegments.Pop()->RemoveFromParent();
	while (ReadySegments.Num() < Members.Num())
	{
		UWidget* Segment = PDUIAuthored::CloneBranch(*this, *ReadySegmentTemplate);
		if (!Segment) return;
		auto* SegmentSlot = ReadySegmentList->AddChildToHorizontalBox(Segment);
		SegmentSlot->SetVerticalAlignment(VAlign_Center);
		SegmentSlot->SetPadding(FMargin(ReadySegments.IsEmpty() ? 0.f : 5.f, 0.f, 0.f, 0.f));
		Segment->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		ReadySegments.Add(Segment);
	}
	// 칸은 준비한 수만큼 왼쪽부터 찬다. 순서를 멤버에 묶지 않아 누가 나가도 칸이 튀지 않는다.
	int32 Ready = 0;
	for (const FPDStationMemberView& Member : Members) Ready += Member.bReady && !Member.bLeaving;
	for (int32 Index = 0; Index < ReadySegments.Num(); ++Index)
	{
		const bool bOn = Index < Ready;
		if (auto* On = PDUIAuthored::FindDescendant(*ReadySegments[Index], TEXT("Image_On"))) On->SetVisibility(bOn ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (auto* Off = PDUIAuthored::FindDescendant(*ReadySegments[Index], TEXT("Image_Off"))) Off->SetVisibility(bOn ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UPDStationHUDWidget::RefreshBanner()
{
	UWorld* World = GetWorld();
	if (!Banner || !BannerText || !World)
	{
		return;
	}

	const EPDStationPhase Phase = ViewModel->GetPhase();
	const bool bInStation = ViewModel->IsInStation();
	const bool bStationOpen = bInStation && Phase == EPDStationPhase::StationOpen;
	const auto& Members = ViewModel->GetMembers();
	const FPDStationMemberView* Host = Members.FindByPredicate([](const FPDStationMemberView& Member) { return Member.bHost; });
	const FPDStationMemberView* Local = Members.FindByPredicate([](const FPDStationMemberView& Member) { return Member.bLocal; });
	const bool bCanShowHostReady = bStationOpen && Host && Host->bReady
		&& Local && !Local->bHost && !Local->bReady && !Local->bLeaving;
	FTimerManager& Timers = World->GetTimerManager();
	if (!bCanShowHostReady)
	{
		Timers.ClearTimer(HostReadyBannerTimer);
	}
	else if (bWasHostUnready)
	{
		Timers.SetTimer(HostReadyBannerTimer, this, &ThisClass::ExpireHostReadyBanner, 3.f);
	}
	bWasHostUnready = bStationOpen && Host && !Host->bReady;

	const bool bShowDeparture = bInStation && (Phase == EPDStationPhase::Starting || Phase == EPDStationPhase::TravellingToRaid);
	const bool bShowHostReady = HostReadyBannerTimer.IsValid();
	BannerText->SetText(bShowHostReady
		? NSLOCTEXT("PDStation", "HostReadyBanner", "방장이 준비했습니다. 출격하려면 준비를 눌러주세요.")
		: ViewModel->GetStatusText());
	Banner->SetVisibility(bShowDeparture || bShowHostReady ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UPDStationHUDWidget::ExpireHostReadyBanner()
{
	HostReadyBannerTimer.Invalidate();
	RefreshBanner();
}

void UPDStationHUDWidget::RefreshVoteAudio()
{
	const FGuid VoteId = ViewModel->GetExitVoteId();
	const EPDStationExitVoteState VoteState = ViewModel->GetExitVoteState();
	const EPDStationExitVoteResponse Response = ViewModel->GetLocalExitVoteResponse();
	const bool bNewVote = VoteId.IsValid() && VoteId != LastSoundVoteId;
	const bool bVoteStateChanged = bNewVote || VoteState != LastSoundVoteState;
	TOptional<EPDUIFeedbackSound> Cue;
	if (VoteId.IsValid() && VoteState == EPDStationExitVoteState::Voting)
	{
		const int32 Voters = ViewModel->GetExitVoteVoterCount();
		if (bNewVote && Voters > 1) Cue = EPDUIFeedbackSound::VoteStart;
		else if (!bNewVote && !ViewModel->IsLocalHost() && Response == EPDStationExitVoteResponse::Agree
			&& LastSoundVoteResponse != Response && ViewModel->GetExitVoteAgreeCount() < Voters)
		{
			Cue = EPDUIFeedbackSound::VoteAgree;
		}
	}
	else if (bFeedbackInitialized && VoteId.IsValid() && bVoteStateChanged)
	{
		if (VoteState == EPDStationExitVoteState::Rejected) Cue = EPDUIFeedbackSound::VoteRejected;
		if (VoteState == EPDStationExitVoteState::Approved) Cue = EPDUIFeedbackSound::VoteApproved;
	}

	LastSoundVoteId = VoteId;
	LastSoundVoteState = VoteState;
	LastSoundVoteResponse = Response;
	bFeedbackInitialized = true;

	if (Cue.IsSet() || (bVoteStateChanged && VoteState != EPDStationExitVoteState::Voting))
	{
		if (UAudioComponent* Audio = VoteAudio.Get()) Audio->Stop();
		VoteAudio.Reset();
		if (Cue.IsSet())
		{
			if (Cue.GetValue() == EPDUIFeedbackSound::VoteApproved)
			{
				PDUIAudio::Spawn(this, EPDUIFeedbackSound::VoteApproved, true);
			}
			else
			{
				VoteAudio = PDUIAudio::Spawn(this, Cue.GetValue());
			}
		}
	}
}
