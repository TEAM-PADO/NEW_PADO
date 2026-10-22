// Copyright PADO. All Rights Reserved.

#include "UI/Station/PDStationPrepWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/LocalPlayer.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUISubsystem.h"
#include "UI/Station/PDStationWidgetHelpers.h"
#include "UI/Station/PDStationExitVoteWidget.h"
#include "UI/Station/PDStationChoiceButton.h"
#include "UI/Enum/PDUILayer.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "Engine/Texture2D.h"
#include "UObject/ConstructorHelpers.h"

namespace PDStationPrepWidget
{
	const TCHAR* const DefaultButtonClass = TEXT("/Game/PADO/UI/Common/WBP_PDButton.WBP_PDButton_C");
	constexpr float WindowWidth = 680.f;
	/** 남은 시간 표시를 다시 쓰는 주기(초)다. */
	constexpr float CountdownInterval = 0.25f;

	void ShowIf(UWidget* Widget, bool bShow)
	{
		if (Widget) Widget->SetVisibility(bShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}

	/** 버튼 이름 뒤에 재요청까지 남은 초를 붙인다. */
	FText WithRetrySeconds(const FText& Label, float Seconds)
	{
		return Seconds > 0.f
			? FText::Format(UPDStationViewModel::Text(TEXT("Station.Vote.RetryFormat")), Label, FText::AsNumber(FMath::CeilToInt(Seconds)))
			: Label;
	}
}

UPDStationPrepWidget::UPDStationPrepWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputMode = EPDUIInputMode::Menu;
	bIsBackHandler = true;
	static ConstructorHelpers::FObjectFinder<UTexture2D> Atlas(TEXT("/Game/PADO/UI/Station/T_StationPrepAtlas.T_StationPrepAtlas"));
	if (Atlas.Succeeded()) PreparationAtlas = Atlas.Object;
}

TSharedRef<SWidget> UPDStationPrepWidget::RebuildWidget()
{
	if (!IsExitVoteView() && !WidgetTree->RootWidget) BuildPreparationLayout();
	if (!WidgetTree->RootWidget)
	{
		const UPDUITheme& Theme = *UPDUITheme::Resolve(this);
		UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>();
		WidgetTree->RootWidget = Root;

		UImage* Dim = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_Dim"));
		Dim->SetColorAndOpacity(Theme.Dim);
		UOverlaySlot* DimSlot = Root->AddChildToOverlay(Dim);
		DimSlot->SetHorizontalAlignment(HAlign_Fill);
		DimSlot->SetVerticalAlignment(VAlign_Fill);

		USizeBox* WindowSize = WidgetTree->ConstructWidget<USizeBox>();
		WindowSize->SetWidthOverride(PDStationPrepWidget::WindowWidth);
		UOverlaySlot* WindowSlot = Root->AddChildToOverlay(WindowSize);
		WindowSlot->SetHorizontalAlignment(HAlign_Center);
		WindowSlot->SetVerticalAlignment(VAlign_Center);

		UBorder* Window = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_Window"));
		Window->SetPadding(Theme.PanelPadding);
		WindowSize->AddChild(Window);

		UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>();
		Window->AddChild(Body);
		PDStationUI::AddText(*WidgetTree, *Body, Theme, UPDStationViewModel::Text(IsExitVoteView() ? TEXT("Station.Vote.Title") : TEXT("Station.Prep.Title")), TEXT("Text_Title"), true);
		const float TextWidth = PDStationPrepWidget::WindowWidth - Theme.PanelPadding.Left - Theme.PanelPadding.Right;
		if (IsExitVoteView())
		{
			UCommonTextBlock* Hint = PDStationUI::AddText(*WidgetTree, *Body, Theme,
				UPDStationViewModel::Text(TEXT("Station.Vote.Hint")), TEXT("Text_Hint"), false, true);
			Hint->SetWrapTextAt(TextWidth);
		}
		StatusText = PDStationUI::AddText(*WidgetTree, *Body, Theme, FText::GetEmpty(), TEXT("Text_Status"));
		StatusText->SetWrapTextAt(TextWidth);
		MemberList = WidgetTree->ConstructWidget<UVerticalBox>();
		Body->AddChildToVerticalBox(MemberList)->SetPadding(FMargin(0.f, 8.f, 0.f, 8.f));
		NoticeText = PDStationUI::AddText(*WidgetTree, *Body, Theme, FText::GetEmpty(), TEXT("Text_Notice"));
		NoticeText->SetWrapTextAt(TextWidth);

		// 확인 쪽 버튼을 왼쪽, 닫기를 오른쪽에 둔다.
		UHorizontalBox* Buttons = WidgetTree->ConstructWidget<UHorizontalBox>();
		Body->AddChildToVerticalBox(Buttons)->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f));
		if (IsExitVoteView())
		{
			AgreeButton = AddButton(*Buttons, UPDStationViewModel::Text(TEXT("Station.Vote.Agree")), true);
			DisagreeButton = AddButton(*Buttons, UPDStationViewModel::Text(TEXT("Station.Vote.Disagree")), false);
			HostVoteButton = AddButton(*Buttons, UPDStationViewModel::Text(TEXT("Station.Vote.Start")), false);
			if (AgreeButton) AgreeButton->OnClicked().AddUObject(this, &ThisClass::HandleAgreeClicked);
			if (DisagreeButton) DisagreeButton->OnClicked().AddUObject(this, &ThisClass::HandleDisagreeClicked);
			if (HostVoteButton) HostVoteButton->OnClicked().AddUObject(this, &ThisClass::HandleHostVoteClicked);
		}
		else
		{
			ReadyButton = AddButton(*Buttons, UPDStationViewModel::Text(TEXT("Station.Button.Ready")), true);
			VoteEntryButton = AddButton(*Buttons, UPDStationViewModel::Text(TEXT("Station.Vote.Start")), false);
			StartButton = AddButton(*Buttons, UPDStationViewModel::Text(TEXT("Station.Button.Start")), false);
			if (ReadyButton) ReadyButton->OnClicked().AddUObject(this, &ThisClass::HandleReadyClicked);
			if (VoteEntryButton) VoteEntryButton->OnClicked().AddUObject(this, &ThisClass::HandleVoteEntryClicked);
			if (StartButton) StartButton->OnClicked().AddUObject(this, &ThisClass::HandleStartClicked);
		}
		CloseButton = AddButton(*Buttons, UPDStationViewModel::Text(TEXT("Station.Button.Close")), false);
		if (CloseButton) CloseButton->OnClicked().AddUObject(this, &ThisClass::HandleCloseClicked);
	}
	return Super::RebuildWidget();
}

UPDButtonBase* UPDStationPrepWidget::AddButton(UHorizontalBox& Row, const FText& Label, bool bFirst)
{
	if (!ButtonClass)
	{
		ButtonClass = LoadClass<UPDButtonBase>(nullptr, PDStationPrepWidget::DefaultButtonClass);
	}
	if (!ButtonClass)
	{
		return nullptr;
	}

	UPDButtonBase* Button = CreateWidget<UPDButtonBase>(this, ButtonClass);
	Button->SetButtonText(Label);
	if (UHorizontalBoxSlot* ButtonSlot = Row.AddChildToHorizontalBox(Button))
	{
		ButtonSlot->SetPadding(FMargin(bFirst ? 0.f : 12.f, 0.f, 0.f, 0.f));
	}
	return Button;
}

void UPDStationPrepWidget::NativeConstruct()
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
		ViewChangedHandle = ViewModel->OnStationViewChanged.AddUObject(this, &ThisClass::Refresh, true);
	}
	Refresh();
}

void UPDStationPrepWidget::NativeDestruct()
{
	CloseRegionPicker();
	if (ViewModel)
	{
		ViewModel->OnStationViewChanged.Remove(ViewChangedHandle);
	}
	ViewChangedHandle.Reset();
	Super::NativeDestruct();
}

void UPDStationPrepWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	// 창을 다시 열면 지난번 거절 사유는 보이지 않게 한다.
	if (ViewModel)
	{
		ViewModel->ClearNotice();
	}
}

void UPDStationPrepWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// 투표 남은 시간과 재요청 대기는 서버 시각으로 계산되므로 알림 없이 줄어든다. 그동안만 주기적으로 다시 그린다.
	CountdownRemaining -= InDeltaTime;
	if (ViewModel && CountdownRemaining <= 0.f && (ViewModel->IsExitVoteActive() || ViewModel->GetExitVoteRetrySeconds() > 0.f))
	{
		CountdownRemaining = PDStationPrepWidget::CountdownInterval;
		// 참가자 줄은 상태가 바뀔 때만 다시 만들고, 여기서는 시간이 들어간 문구와 버튼만 고친다.
		Refresh(false);
	}
}

bool UPDStationPrepWidget::NativeOnHandleBackAction()
{
	if (RegionPicker) { CloseRegionPicker(); return true; }
	DeactivateWidget();
	return true;
}

UWidget* UPDStationPrepWidget::NativeGetDesiredFocusTarget() const
{
	if (!IsExitVoteView())
	{
		return ViewModel && ViewModel->IsLocalHost() ? ReadyButton.Get() : MapButton.Get();
	}
	if (ViewModel && ViewModel->IsLocalHost())
	{
		return HostVoteButton;
	}
	return ViewModel && ViewModel->CanRespondExitVote() ? AgreeButton.Get() : CloseButton.Get();
}

void UPDStationPrepWidget::Refresh(const bool bRebuildMembers)
{
	if (!ViewModel || !StatusText || !MemberList)
	{
		return;
	}

	// 출격이 시작되면 창을 닫아 HUD의 진행 표시가 보이게 한다. 투표 창은 승인 뒤 정거장을 닫는 동안 결과를 보인다.
	const EPDStationPhase Phase = ViewModel->GetPhase();
	const bool bKeepOpen = Phase == EPDStationPhase::StationOpen || (IsExitVoteView() && Phase == EPDStationPhase::Closing);
	if (ViewModel->IsInStation() && !bKeepOpen && IsActivated())
	{
		DeactivateWidget();
		return;
	}

	const UPDUITheme& Theme = *UPDUITheme::Resolve(this);
	StatusText->SetText(IsExitVoteView() ? ViewModel->GetExitVoteStatusText() : ViewModel->GetStatusText());
	if (bRebuildMembers)
	{
		if (IsExitVoteView()) PDStationUI::FillMembers(*WidgetTree, *MemberList, Theme, ViewModel->GetMembers(),
			ViewModel->GetExitVoteState() != EPDStationExitVoteState::Idle);
		else FillPreparationMembers();
	}

	const FText& Notice = ViewModel->GetNoticeText();
	NoticeText->SetText(Notice);
	NoticeText->SetVisibility(Notice.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

	const bool bHost = ViewModel->IsLocalHost();
	const float RetrySeconds = ViewModel->GetExitVoteRetrySeconds();
	if (IsExitVoteView())
	{
		// 참가자는 진행 중인 투표에만 응답한다. 이미 고른 쪽은 "~함"으로 보여 다시 누를 필요가 없게 한다.
		const EPDStationExitVoteResponse Response = ViewModel->GetLocalExitVoteResponse();
		const bool bRespond = !bHost && ViewModel->IsExitVoteActive();
		PDStationPrepWidget::ShowIf(AgreeButton, bRespond);
		PDStationPrepWidget::ShowIf(DisagreeButton, bRespond);
		if (AgreeButton)
		{
			AgreeButton->SetButtonText(UPDStationViewModel::Text(Response == EPDStationExitVoteResponse::Agree ? TEXT("Station.Vote.Agreed") : TEXT("Station.Vote.Agree")));
			AgreeButton->SetIsEnabled(ViewModel->CanRespondExitVote() && Response != EPDStationExitVoteResponse::Agree);
		}
		if (DisagreeButton)
		{
			DisagreeButton->SetIsEnabled(ViewModel->CanRespondExitVote());
		}
		// 방장은 투표 중이면 취소, 아니면 (재요청 대기가 끝난 뒤) 다시 시작할 수 있다.
		PDStationPrepWidget::ShowIf(HostVoteButton, bHost);
		if (HostVoteButton && bHost)
		{
			const bool bActive = ViewModel->IsExitVoteActive();
			HostVoteButton->SetButtonText(bActive ? UPDStationViewModel::Text(TEXT("Station.Vote.Cancel"))
				: PDStationPrepWidget::WithRetrySeconds(UPDStationViewModel::Text(TEXT("Station.Vote.Start")), RetrySeconds));
			HostVoteButton->SetIsEnabled(bActive ? ViewModel->CanCancelExitVote() : ViewModel->CanStartExitVote());
		}
		return;
	}

	if (ReadyButton)
	{
		ReadyButton->SetButtonText(UPDStationViewModel::Text(ViewModel->IsLocalReady() ? TEXT("Station.Button.Unready") : TEXT("Station.Button.Ready")));
		ReadyButton->SetIsEnabled(ViewModel->CanToggleReady());
	}
	if (VoteEntryButton)
	{
		// 방장은 언제든 종료 투표를 열 수 있고, 투표 중에는 누구나 투표 창을 다시 연다.
		const bool bActive = ViewModel->IsExitVoteActive();
		PDStationPrepWidget::ShowIf(VoteEntryButton, bHost || bActive);
		VoteEntryButton->SetButtonText(bActive ? UPDStationViewModel::Text(TEXT("Station.Vote.Open"))
			: PDStationPrepWidget::WithRetrySeconds(UPDStationViewModel::Text(TEXT("Station.Vote.Start")), RetrySeconds));
		VoteEntryButton->SetIsEnabled(bActive || ViewModel->CanStartExitVote());
	}
	if (StartButton)
	{
		// 시작 버튼은 방장에게만 보이고, 전원이 준비해야 눌린다.
		PDStationPrepWidget::ShowIf(StartButton, bHost);
		StartButton->SetIsEnabled(ViewModel->CanStartRaid());
	}
	if (!IsExitVoteView()) RefreshPreparation();
}

void UPDStationPrepWidget::HandleReadyClicked()
{
	if (ViewModel)
	{
		if (!IsExitVoteView()) ViewModel->RequestHostDeparture();
	}
}

void UPDStationPrepWidget::HandleVoteEntryClicked()
{
	if (!ViewModel)
	{
		return;
	}
	// 방장이 투표를 시작하면 정거장 HUD가 투표 창을 연다. 이미 진행 중이면 여기서 바로 연다.
	if (!ViewModel->IsExitVoteActive())
	{
		ViewModel->RequestStartExitVote();
		return;
	}
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>())
		{
			UI->PushWidgetToLayer(EPDUILayer::Menu, UPDStationExitVoteWidget::StaticClass());
		}
	}
}

void UPDStationPrepWidget::HandleStartClicked()
{
	if (ViewModel)
	{
		ViewModel->RequestStartRaid();
	}
}

void UPDStationPrepWidget::HandleAgreeClicked()
{
	if (ViewModel)
	{
		ViewModel->RequestRespondExitVote(true);
	}
}

void UPDStationPrepWidget::HandleDisagreeClicked()
{
	if (ViewModel)
	{
		ViewModel->RequestRespondExitVote(false);
	}
}

void UPDStationPrepWidget::HandleHostVoteClicked()
{
	if (!ViewModel)
	{
		return;
	}
	if (ViewModel->IsExitVoteActive()) ViewModel->RequestCancelExitVote();
	else ViewModel->RequestStartExitVote();
}

void UPDStationPrepWidget::HandleCloseClicked()
{
	DeactivateWidget();
}
