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
#include "UI/Station/ViewModel/PDStationViewModel.h"

namespace PDStationPrepWidget
{
	const TCHAR* const DefaultButtonClass = TEXT("/Game/PADO/UI/Common/WBP_PDButton.WBP_PDButton_C");
	constexpr float WindowWidth = 680.f;
}

UPDStationPrepWidget::UPDStationPrepWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputMode = EPDUIInputMode::Menu;
	bIsBackHandler = true;
}

TSharedRef<SWidget> UPDStationPrepWidget::RebuildWidget()
{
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
		PDStationUI::AddText(*WidgetTree, *Body, Theme, UPDStationViewModel::Text(TEXT("Station.Prep.Title")), TEXT("Text_Title"), true);
		StatusText = PDStationUI::AddText(*WidgetTree, *Body, Theme, FText::GetEmpty(), TEXT("Text_Status"));
		MemberList = WidgetTree->ConstructWidget<UVerticalBox>();
		Body->AddChildToVerticalBox(MemberList)->SetPadding(FMargin(0.f, 8.f, 0.f, 8.f));
		NoticeText = PDStationUI::AddText(*WidgetTree, *Body, Theme, FText::GetEmpty(), TEXT("Text_Notice"));

		// 확인 쪽 버튼을 왼쪽, 닫기를 오른쪽에 둔다.
		UHorizontalBox* Buttons = WidgetTree->ConstructWidget<UHorizontalBox>();
		Body->AddChildToVerticalBox(Buttons)->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f));
		ReadyButton = AddButton(*Buttons, UPDStationViewModel::Text(TEXT("Station.Button.Ready")), true);
		StartButton = AddButton(*Buttons, UPDStationViewModel::Text(TEXT("Station.Button.Start")), false);
		CloseButton = AddButton(*Buttons, UPDStationViewModel::Text(TEXT("Station.Button.Close")), false);
		if (ReadyButton) ReadyButton->OnClicked().AddUObject(this, &ThisClass::HandleReadyClicked);
		if (StartButton) StartButton->OnClicked().AddUObject(this, &ThisClass::HandleStartClicked);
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
		ViewChangedHandle = ViewModel->OnStationViewChanged.AddUObject(this, &ThisClass::Refresh);
	}
	Refresh();
}

void UPDStationPrepWidget::NativeDestruct()
{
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

bool UPDStationPrepWidget::NativeOnHandleBackAction()
{
	DeactivateWidget();
	return true;
}

UWidget* UPDStationPrepWidget::NativeGetDesiredFocusTarget() const
{
	return ReadyButton;
}

void UPDStationPrepWidget::Refresh()
{
	if (!ViewModel || !StatusText || !MemberList)
	{
		return;
	}

	// 출격이 시작되면 창을 닫아 HUD의 진행 표시가 보이게 한다.
	const EPDStationPhase Phase = ViewModel->GetPhase();
	if (ViewModel->IsInStation() && Phase != EPDStationPhase::StationOpen && IsActivated())
	{
		DeactivateWidget();
		return;
	}

	const UPDUITheme& Theme = *UPDUITheme::Resolve(this);
	StatusText->SetText(ViewModel->GetStatusText());
	PDStationUI::FillMembers(*WidgetTree, *MemberList, Theme, ViewModel->GetMembers());

	const FText& Notice = ViewModel->GetNoticeText();
	NoticeText->SetText(Notice);
	NoticeText->SetVisibility(Notice.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

	if (ReadyButton)
	{
		ReadyButton->SetButtonText(UPDStationViewModel::Text(ViewModel->IsLocalReady() ? TEXT("Station.Button.Unready") : TEXT("Station.Button.Ready")));
		ReadyButton->SetIsEnabled(ViewModel->CanToggleReady());
	}
	if (StartButton)
	{
		// 시작 버튼은 방장에게만 보이고, 전원이 준비해야 눌린다.
		StartButton->SetVisibility(ViewModel->IsLocalHost() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		StartButton->SetIsEnabled(ViewModel->CanStartRaid());
	}
}

void UPDStationPrepWidget::HandleReadyClicked()
{
	if (ViewModel)
	{
		ViewModel->RequestToggleReady();
	}
}

void UPDStationPrepWidget::HandleStartClicked()
{
	if (ViewModel)
	{
		ViewModel->RequestStartRaid();
	}
}

void UPDStationPrepWidget::HandleCloseClicked()
{
	DeactivateWidget();
}
