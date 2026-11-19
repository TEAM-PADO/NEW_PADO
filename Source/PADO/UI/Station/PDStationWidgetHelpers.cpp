// Copyright PADO. All Rights Reserved.

#include "UI/Station/PDStationWidgetHelpers.h"

#include "Blueprint/WidgetTree.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "CommonTextBlock.h"
#include "Components/PanelSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "Engine/Texture2D.h"
#include "UI/Station/PDStationPartyWidget.h"

FSlateBrush PDStationUI::RegionThumbnail(const FPDStationRegionOption& Region)
{
	FSlateBrush Brush=Region.Thumbnail;
	if (!Brush.GetResourceObject() && Region.Id==TEXT("CityHall"))
	{
		if (auto* Texture=LoadObject<UTexture2D>(nullptr,TEXT("/Game/PADO/UI/Station/T_StationPrepAtlas.T_StationPrepAtlas")))
		{
			Brush.SetResourceObject(Texture); Brush.ImageSize=FVector2D(512,512);
			Brush.DrawAs=ESlateBrushDrawType::Image;
			Brush.SetUVRegion(FBox2D(FVector2D(1.0/3.0,.5),FVector2D(2.0/3.0,1)));
		}
	}
	if (!Brush.GetResourceObject()) Brush.DrawAs=ESlateBrushDrawType::NoDrawType;
	return Brush;
}

void PDStationUI::FillMembers(UUserWidget& Owner,UVerticalBox& List,const UPDUITheme& Theme,const TArray<FPDStationMemberView>& Members,UCommonTextBlock* Prototype,bool bExitVote,TSubclassOf<UPDStationMemberWidget> MemberClass)
{
	List.ClearChildren();
	for (const FPDStationMemberView& Member : Members)
	{
		if (!bExitVote && MemberClass)
		{
			auto* Row=CreateWidget<UPDStationMemberWidget>(&Owner,MemberClass);
			Row->SetMember(Member);
			List.AddChildToVerticalBox(Row)->SetPadding(UPDUITheme::Get()->MemberRowPadding);
			continue;
		}
		if (auto* RowTemplate = Owner.GetWidgetFromName(TEXT("StationMemberRowTemplate")); RowTemplate && !bExitVote)
		{
			if (auto* Row = PDUIAuthored::CloneBranch(Owner, *RowTemplate))
			{
				Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
				List.AddChildToVerticalBox(Row); PDUIAuthored::CopyVerticalSlot(*RowTemplate, *Row);
				if (auto* Name = Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Row, TEXT("Text_MemberName"))))
				{
					Name->SetText(FText::Format(INVTEXT("{0}{1}{2}"), Member.Name,
						Member.bHost ? INVTEXT(" · 방장") : FText::GetEmpty(), Member.bLocal ? INVTEXT(" · 나") : FText::GetEmpty()));
					Name->SetToolTipText(Member.Name);
				}
				if (auto* State = Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Row, TEXT("Text_MemberReady"))))
				{
					State->SetText(Member.bLeaving ? INVTEXT("나가는 중") : Member.bReady ? INVTEXT("✓ 준비 완료") : INVTEXT("준비 전"));
				}
			}
			continue;
		}
		FText Tags = FText::GetEmpty();
		if (Member.bHost && Member.bLocal)
		{
			Tags = FText::Format(INVTEXT("{0}{1}"), UPDStationViewModel::Text(TEXT("Station.Member.HostTag")), UPDStationViewModel::Text(TEXT("Station.Member.YouTag")));
		}
		else if (Member.bHost)
		{
			Tags = UPDStationViewModel::Text(TEXT("Station.Member.HostTag"));
		}
		else if (Member.bLocal)
		{
			Tags = UPDStationViewModel::Text(TEXT("Station.Member.YouTag"));
		}

		// 출격 준비와 세션 종료 투표를 별도 화면 상태로 표시한다. 나가는 참가자는 투표 대상이 아니다.
		const TCHAR* StateKey = TEXT("Station.Member.NotReady");
		bool bPositive = Member.bReady;
		if (Member.bLeaving)
		{
			StateKey = TEXT("Station.Member.Leaving");
			bPositive = false;
		}
		else if (bExitVote)
		{
			StateKey = Member.ExitVoteResponse == EPDStationExitVoteResponse::Agree ? TEXT("Station.Vote.MemberAgree")
				: Member.ExitVoteResponse == EPDStationExitVoteResponse::Disagree ? TEXT("Station.Vote.MemberDisagree")
				: TEXT("Station.Vote.MemberPending");
			bPositive = Member.ExitVoteResponse == EPDStationExitVoteResponse::Agree;
		}
		else if (Member.bReady)
		{
			StateKey = TEXT("Station.Member.Ready");
		}
		FFormatNamedArguments Args;
		Args.Add(TEXT("Name"), Member.Name);
		Args.Add(TEXT("Tags"), Tags);
		Args.Add(TEXT("State"), UPDStationViewModel::Text(StateKey));

		UCommonTextBlock* Line=PDUIAuthored::Clone(Owner,Prototype);
		if (!Line) continue;
		Line->SetText(FText::Format(UPDStationViewModel::Text(TEXT("Station.Member.Format")),Args));
		List.AddChildToVerticalBox(Line);
		PDUIAuthored::CopyVerticalSlot(*Prototype,*Line);
		// Vote rows use the light panel's authored text style. Dark HUD colours
		// must not overwrite it when responses refresh or the screen reopens.
		if (!bExitVote) Line->SetColorAndOpacity(bPositive ? Theme.Foreground : Theme.Muted);
	}
}
