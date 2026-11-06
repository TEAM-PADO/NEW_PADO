#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/PDStationPreparationView.h"
#include "UI/Station/PDStationChoiceButton.h"
#include "UI/Station/PDStationWidgetHelpers.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/PDUISubsystem.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Engine/LocalPlayer.h"

void UPDStationPrepWidget::BuildMenuDepartureLayout()
{
	if (!PreparationView) return;
	auto& View = *PreparationView;
	RegionList = PDUIAuthored::Find<UVerticalBox>(View, TEXT("RegionList"));
	RegionCardTemplate = PDUIAuthored::Find<USizeBox>(View, TEXT("RegionCardTemplate"));
	MemberList = PDUIAuthored::Find<UVerticalBox>(View, TEXT("MemberList"));
	MemberTemplate = PDUIAuthored::Find<UCommonTextBlock>(View, TEXT("MemberTemplate"));
	NoticeText = PDUIAuthored::Find<UCommonTextBlock>(View, TEXT("NoticeText"));
	StatusText = PDUIAuthored::Find<UCommonTextBlock>(View, TEXT("StatusText"));
	if (auto* Background = PDUIAuthored::Find<UImage>(View, TEXT("DepartureBackdropArt"))) MenuDepartureBackdrop = Background->GetBrush();
	if (auto* Back = PDUIAuthored::Find<UPDButtonBase>(View, TEXT("DepartureBackButton")))
		Back->OnClicked().AddWeakLambda(this, [this] { NativeOnHandleBackAction(); });
	if (auto* Confirm = PDUIAuthored::Find<UPDButtonBase>(View, TEXT("DepartureConfirmButton")))
		Confirm->OnClicked().AddUObject(this, &ThisClass::ConfirmDepartureRegion);
}

void UPDStationPrepWidget::PreviewDepartureRegion(FName RegionId)
{
	if (!bMenuDepartureFlow) return;
	PreviewDepartureRegionId = RegionId;
	RefreshMenuDeparture();
}

void UPDStationPrepWidget::ConfirmDepartureRegion()
{
	if (!ViewModel || ViewModel->IsSelectionPending()) return;
	const auto* Region = ViewModel->GetRegions().FindByPredicate([this](const auto& R) { return R.Id == PreviewDepartureRegionId; });
	if (!Region || !Region->bAvailable || Region->Id.IsNone()) return;
	if (!ViewModel->IsLocalHost() || ViewModel->GetSelectedRegionId() == Region->Id)
	{
		if (ViewModel->GetSelectedRegionId() != Region->Id) return;
		if (auto* Player = GetOwningLocalPlayer()) if (auto* UI = Player->GetSubsystem<UPDUISubsystem>()) UI->OpenStationLoadoutReview(*this);
		return;
	}
	ConfirmedDepartureRegionId = Region->Id;
	if (!ViewModel->RequestSelection(EPDStationSelectionKind::Region, Region->Id)) ConfirmedDepartureRegionId = NAME_None;
	RefreshMenuDeparture();
}

void UPDStationPrepWidget::RefreshMenuDeparture()
{
	if (!ViewModel || !PreparationView || !RegionList) return;
	if (ViewModel->IsInStation() && ViewModel->GetPhase() != EPDStationPhase::StationOpen)
	{
		if (IsActivated()) DeactivateWidget();
		return;
	}
	const auto Regions = RegionOptions();
	if (RenderedRegionRevision != ViewModel->GetRegionRevision())
	{
		RenderedRegionRevision = ViewModel->GetRegionRevision();
		RegionList->ClearChildren(); RegionCards.Reset();
		for (const auto& Region : Regions)
		{
			auto* Row = PDUIAuthored::Clone(*PreparationView, RegionCardTemplate.Get());
			if (!Row) continue;
			Row->SetVisibility(ESlateVisibility::Visible);
			RegionList->AddChildToVerticalBox(Row); PDUIAuthored::CopyVerticalSlot(*RegionCardTemplate, *Row);
			auto* Card = Cast<UPDStationChoiceButton>(PDUIAuthored::FindDescendant(*Row, TEXT("RegionChoice")));
			if (!Card) continue;
			RegionCards.Add(Card);
			Card->SetPresentation(Region.Thumbnail, Region.Name, Region.bAvailable ? INVTEXT("목적지 보기") : Region.UnavailableReason);
			Card->OnClicked().AddWeakLambda(this, [this, Id = Region.Id] { PreviewDepartureRegion(Id); });
		}
	}
	const auto* Preview = Regions.FindByPredicate([this](const auto& Region) { return Region.Id == PreviewDepartureRegionId && !Region.Id.IsNone(); });
	if (auto* Hint = PreparationView->GetWidgetFromName(TEXT("DepartureSelectHint")))
		Hint->SetVisibility(!Preview && !Regions.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (!Preview) if (auto* Background = PDUIAuthored::Find<UImage>(*PreparationView, TEXT("DepartureBackdropArt"))) Background->SetBrush(MenuDepartureBackdrop);
	if (auto* Detail = PreparationView->GetWidgetFromName(TEXT("DepartureDetailPanel"))) Detail->SetVisibility(Preview ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (auto* Empty = PreparationView->GetWidgetFromName(TEXT("DepartureEmptyText"))) Empty->SetVisibility(Regions.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (Preview)
	{
		if (auto* Name = PDUIAuthored::Find<UCommonTextBlock>(*PreparationView, TEXT("DepartureRegionName"))) Name->SetText(Preview->Name);
		if (auto* Art = PDUIAuthored::Find<UImage>(*PreparationView, TEXT("DepartureRegionArt"))) Art->SetBrush(Preview->Thumbnail);
		if (auto* Background = PDUIAuthored::Find<UImage>(*PreparationView, TEXT("DepartureBackdropArt"))) Background->SetBrush(Preview->Thumbnail);
		if (auto* Reason = PDUIAuthored::Find<UCommonTextBlock>(*PreparationView, TEXT("DepartureRegionReason")))
			Reason->SetText(!Preview->UnavailableReason.IsEmpty() ? Preview->UnavailableReason : INVTEXT("현재 장비와 휴대품을 확인한 뒤 준비합니다."));
		if (auto* Confirm = PDUIAuthored::Find<UPDButtonBase>(*PreparationView, TEXT("DepartureConfirmButton")))
		{
			Confirm->SetButtonText(ViewModel->IsSelectionPending() ? INVTEXT("선택 중") : ViewModel->IsLocalHost() ? INVTEXT("목적지 선택") : INVTEXT("장비 확인"));
			Confirm->SetIsEnabled(Preview->bAvailable && ViewModel->CanToggleReady() && !ViewModel->IsSelectionPending()
				&& (ViewModel->IsLocalHost() || Preview->Id == ViewModel->GetSelectedRegionId()));
		}
	}
	for (int32 Index = 0; Index < RegionCards.Num(); ++Index)
		if (Regions.IsValidIndex(Index)) RegionCards[Index]->SetConfirmed(Regions[Index].Id == PreviewDepartureRegionId);
	if (MemberList && MemberTemplate) PDStationUI::FillMembers(*PreparationView, *MemberList, *UPDUITheme::Resolve(PreparationView), ViewModel->GetMembers(), MemberTemplate, false);
	if (StatusText) StatusText->SetText(FText::Format(INVTEXT("참가자 {0} · 준비 {1}"), ViewModel->GetMembers().Num(), ViewModel->GetReadyCount()));
	if (NoticeText) { NoticeText->SetText(ViewModel->GetNoticeText()); NoticeText->SetVisibility(ViewModel->GetNoticeText().IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible); }
	if (!ConfirmedDepartureRegionId.IsNone() && !ViewModel->IsSelectionPending())
	{
		const bool bConfirmed = ConfirmedDepartureRegionId == ViewModel->GetSelectedRegionId();
		ConfirmedDepartureRegionId = NAME_None;
		if (bConfirmed) if (auto* Player = GetOwningLocalPlayer()) if (auto* UI = Player->GetSubsystem<UPDUISubsystem>()) UI->OpenStationLoadoutReview(*this);
	}
}
