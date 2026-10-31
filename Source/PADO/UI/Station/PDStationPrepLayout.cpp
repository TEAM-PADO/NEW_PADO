#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/PDStationChoiceButton.h"
#include "UI/Station/PDStationPreparationView.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "UI/Station/PDStationWidgetHelpers.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "GameFramework/PlayerController.h"

namespace PDPrep { FText Text(const TCHAR* Key) { return UPDStationViewModel::Text(Key); } }

TArray<FPDStationRegionOption> UPDStationPrepWidget::RegionOptions() const
{
	TArray<FPDStationRegionOption> Result=ViewModel?ViewModel->GetRegions():TArray<FPDStationRegionOption>();
	for (auto& Region:Result)
	{
		Region.Thumbnail=PDStationUI::RegionThumbnail(Region);
	}
	return Result;
}

void UPDStationPrepWidget::BuildPreparationLayout()
{
	if (!PreparationView) return;
	auto& View=*PreparationView;
	if (auto* Pages=PDUIAuthored::Find<UWidgetSwitcher>(View,TEXT("Switcher_Pages"))) Pages->SetActiveWidgetIndex(IsExitVoteView()?1:0);
	PreparationRoot=PDUIAuthored::Find<UOverlay>(View,TEXT("PreparationRoot"));
	MainPanel=PDUIAuthored::Find<UBorder>(View,TEXT("MainPanel"));
	MapButton=PDUIAuthored::Find<UPDStationChoiceButton>(View,TEXT("MapButton"));
	SelectionHint=PDUIAuthored::Find<UCommonTextBlock>(View,TEXT("SelectionHint"));
	TeamCount=PDUIAuthored::Find<UCommonTextBlock>(View,TEXT("TeamCount"));
	PrepMemberTemplate=PDUIAuthored::Find<USizeBox>(View,TEXT("PrepMemberTemplate"));
	MemberTemplate=PDUIAuthored::Find<UCommonTextBlock>(View,TEXT("VoteMemberTemplate"));
	RegionCardTemplate=PDUIAuthored::Find<USizeBox>(View,TEXT("RegionCardTemplate"));
	RegionList=PDUIAuthored::Find<UVerticalBox>(View,TEXT("RegionList"));
	const bool Vote=IsExitVoteView();
	StatusText=PDUIAuthored::Find<UCommonTextBlock>(View,Vote?TEXT("VoteStatusText"):TEXT("StatusText"));
	NoticeText=PDUIAuthored::Find<UCommonTextBlock>(View,Vote?TEXT("VoteNoticeText"):TEXT("NoticeText"));
	MemberList=PDUIAuthored::Find<UVerticalBox>(View,Vote?TEXT("VoteMemberList"):TEXT("MemberList"));
	CloseButton=PDUIAuthored::Find<UPDButtonBase>(View,Vote?TEXT("VoteCloseButton"):TEXT("CloseButton"));
	if (CloseButton) CloseButton->OnClicked().AddUObject(this,&ThisClass::HandleCloseClicked);
	if (Vote)
	{
		AgreeButton=PDUIAuthored::Find<UPDButtonBase>(View,TEXT("AgreeButton"));
		DisagreeButton=PDUIAuthored::Find<UPDButtonBase>(View,TEXT("DisagreeButton"));
		HostVoteButton=PDUIAuthored::Find<UPDButtonBase>(View,TEXT("HostVoteButton"));
		if (AgreeButton) AgreeButton->OnClicked().AddUObject(this,&ThisClass::HandleAgreeClicked);
		if (DisagreeButton) DisagreeButton->OnClicked().AddUObject(this,&ThisClass::HandleDisagreeClicked);
		if (HostVoteButton) HostVoteButton->OnClicked().AddUObject(this,&ThisClass::HandleHostVoteClicked);
	}
	else
	{
		ReadyButton=PDUIAuthored::Find<UPDButtonBase>(View,TEXT("ReadyButton"));
		CancelReadyButton=PDUIAuthored::Find<UPDButtonBase>(View,TEXT("CancelReadyButton"));
		VoteEntryButton=PDUIAuthored::Find<UPDButtonBase>(View,TEXT("VoteEntryButton"));
		if (ReadyButton) ReadyButton->OnClicked().AddUObject(this,&ThisClass::HandleReadyClicked);
		if (CancelReadyButton) CancelReadyButton->OnClicked().AddWeakLambda(this,[this]{if(ViewModel)ViewModel->RequestToggleReady();});
		if (VoteEntryButton) VoteEntryButton->OnClicked().AddUObject(this,&ThisClass::HandleVoteEntryClicked);
		if (MapButton) MapButton->OnClicked().AddUObject(this,&ThisClass::OpenRegionPicker);
	}
	if (auto* Back=PDUIAuthored::Find<UPDButtonBase>(View,TEXT("PickerBackButton"))) Back->OnClicked().AddUObject(this,&ThisClass::CloseRegionPicker);
}

void UPDStationPrepWidget::FillPreparationMembers()
{
	if (!PreparationView || !MemberList || !ViewModel || !PrepMemberTemplate) return;
	MemberList->ClearChildren();
	const auto& Theme=*UPDUITheme::Resolve(PreparationView.Get());
	for (const auto& Member:ViewModel->GetMembers())
	{
		auto* Row=PDUIAuthored::Clone(*PreparationView,PrepMemberTemplate.Get());
		MemberList->AddChildToVerticalBox(Row);
		PDUIAuthored::CopyVerticalSlot(*PrepMemberTemplate,*Row);
		FText Name=Member.Name;
		if(Member.bHost) Name=FText::Format(INVTEXT("{0} {1}"),Name,PDPrep::Text(TEXT("Station.Member.HostTag")));
		if(Member.bLocal) Name=FText::Format(INVTEXT("{0} {1}"),Name,PDPrep::Text(TEXT("Station.Member.YouTag")));
		if (auto* Label=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Row,TEXT("Text_MemberName")))) { Label->SetText(Name); Label->SetToolTipText(Name); }
		if (auto* State=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Row,TEXT("Text_MemberReady"))))
		{
			State->SetText(PDPrep::Text(Member.bLeaving?TEXT("Station.Member.Leaving"):Member.bReady?TEXT("Station.Member.Ready"):TEXT("Station.Member.NotReady")));
			State->SetColorAndOpacity(Member.bReady&&!Member.bLeaving?Theme.Positive:Theme.Muted);
		}
	}
}

void UPDStationPrepWidget::RefreshPreparation()
{
	if(!ViewModel || !MapButton) return;
	const auto Regions=RegionOptions();
	const FName RegionId=ViewModel->GetSelectedRegionId();
	const auto* Region=Regions.FindByPredicate([RegionId](const auto& Entry){return !RegionId.IsNone() && Entry.Id==RegionId;});
	MapButton->SetPresentation(Region?Region->Thumbnail:FSlateBrush(),Region?Region->Name:PDPrep::Text(TEXT("Station.Region.Waiting")),PDPrep::Text(ViewModel->IsLocalHost()?TEXT("Station.Region.Change"):TEXT("Station.Region.Browse")));
	MapButton->SetToolTipText(Region?Region->UnavailableReason:PDPrep::Text(TEXT("Station.Region.Waiting")));
	MapButton->SetIsEnabled(ViewModel->CanToggleReady());
	TeamCount->SetText(FText::Format(PDPrep::Text(TEXT("Station.Team.Count")),ViewModel->GetMembers().Num(),ViewModel->GetReadyCount()));
	SelectionHint->SetText(PDPrep::Text(ViewModel->IsSelectionPending()?TEXT("Station.Selection.Pending"):ViewModel->IsLocalHost()?TEXT("Station.Hint.HostDoor"):ViewModel->IsLocalReady()?TEXT("Station.Hint.Unready"):TEXT("Station.Hint.Ready")));
	if (Region && !Region->UnavailableReason.IsEmpty()) SelectionHint->SetText(Region->UnavailableReason);
	if(ReadyButton)
	{
		ReadyButton->SetVisibility(ViewModel->IsLocalHost()?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
		ReadyButton->SetButtonText(PDPrep::Text(ViewModel->IsDepartureWaiting()?TEXT("Station.Departure.WaitingButton"):TEXT("Station.Button.Depart")));
		ReadyButton->SetIsEnabled(ViewModel->CanRequestHostDeparture());
	}
	if(CancelReadyButton)
	{
		CancelReadyButton->SetVisibility(ViewModel->IsLocalHost()&&ViewModel->IsLocalReady()?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
		CancelReadyButton->SetIsEnabled(ViewModel->CanToggleReady());
	}
	if(RegionPicker && !ViewModel->CanToggleReady()) CloseRegionPicker();
	if(RenderedRegionRevision!=ViewModel->GetRegionRevision())
	{
		RenderedRegionRevision=ViewModel->GetRegionRevision();
		if(RegionPicker) { CloseRegionPicker(); OpenRegionPicker(); }
	}
	for(int32 Index=0;Index<RegionCards.Num();++Index)
	{
		RegionCards[Index]->SetIsEnabled(Regions.IsValidIndex(Index) && ViewModel->CanSelectRegion() && Regions[Index].bAvailable && !Regions[Index].Id.IsNone());
		RegionCards[Index]->SetConfirmed(Regions.IsValidIndex(Index) && Regions[Index].Id==RegionId);
	}
}

void UPDStationPrepWidget::OpenRegionPicker()
{
	if (RegionPicker || !ViewModel || !ViewModel->CanToggleReady() || !PreparationView || !RegionList || !RegionCardTemplate) return;
	RegionPicker=PDUIAuthored::Find<UBorder>(*PreparationView,TEXT("RegionPickerPanel"));
	if (!RegionPicker) return;
	MainPanel->SetIsEnabled(false);
	RegionPicker->SetVisibility(ESlateVisibility::Visible);
	RegionList->ClearChildren(); RegionCards.Reset();
	const auto Regions=RegionOptions();
	if (auto* Hint=PreparationView->GetWidgetFromName(TEXT("PickerHostOnly"))) Hint->SetVisibility(ViewModel->IsLocalHost()?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
	if (auto* Empty=PreparationView->GetWidgetFromName(TEXT("PickerEmpty"))) Empty->SetVisibility(Regions.IsEmpty()?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
	for (const auto& Region:Regions)
	{
		auto* Row=PDUIAuthored::Clone(*PreparationView,RegionCardTemplate.Get());
		RegionList->AddChildToVerticalBox(Row); PDUIAuthored::CopyVerticalSlot(*RegionCardTemplate,*Row);
		auto* Card=Cast<UPDStationChoiceButton>(PDUIAuthored::FindDescendant(*Row,TEXT("RegionChoice")));
		if (!Card) continue;
		RegionCards.Add(Card);
		const FText Hint=!Region.UnavailableReason.IsEmpty()?Region.UnavailableReason:PDPrep::Text(ViewModel->IsLocalHost()?TEXT("Station.Region.Select"):TEXT("Station.Region.HostOnly"));
		Card->SetPresentation(Region.Thumbnail,Region.Name,Hint); Card->SetToolTipText(Hint);
		Card->SetConfirmed(Region.Id==ViewModel->GetSelectedRegionId());
		Card->SetIsEnabled(ViewModel->CanSelectRegion() && Region.bAvailable && !Region.Id.IsNone());
		Card->OnClicked().AddWeakLambda(this,[this,Id=Region.Id]{if(ViewModel && ViewModel->RequestSelection(EPDStationSelectionKind::Region,Id))CloseRegionPicker();});
	}
	if (auto* Back=PDUIAuthored::Find<UPDButtonBase>(*PreparationView,TEXT("PickerBackButton")))
		if (GetOwningPlayer() && GetOwningPlayer()->IsLocalController()) Back->SetFocus();
}

void UPDStationPrepWidget::CloseRegionPicker()
{
	if (!RegionPicker) return;
	RegionPicker->SetVisibility(ESlateVisibility::Collapsed); RegionPicker=nullptr; RegionCards.Reset();
	if (RegionList) RegionList->ClearChildren();
	if (MainPanel) MainPanel->SetIsEnabled(true);
	if (IsActivated() && MapButton && IsValid(GetOwningPlayer()) && GetOwningPlayer()->IsLocalController()) MapButton->SetFocus();
}
