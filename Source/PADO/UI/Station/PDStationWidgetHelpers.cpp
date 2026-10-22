// Copyright PADO. All Rights Reserved.

#include "UI/Station/PDStationWidgetHelpers.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/PanelSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "Engine/Texture2D.h"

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

UCommonTextBlock* PDStationUI::AddText(UWidgetTree& Tree, UPanelWidget& Parent, const UPDUITheme& Theme, const FText& Label,
	FName Name, bool bTitle, bool bMuted)
{
	UCommonTextBlock* Text = Tree.ConstructWidget<UCommonTextBlock>(UCommonTextBlock::StaticClass(), Name);
	Text->SetText(Label);
	Text->SetAutoWrapText(true);

	FSlateFontInfo Font = Text->GetFont();
	const FSlateFontInfo& Source = bTitle && Theme.TitleFont.FontObject ? Theme.TitleFont : Theme.BodyFont;
	if (Source.FontObject)
	{
		Font.FontObject = Source.FontObject;
		Font.TypefaceFontName = Source.TypefaceFontName;
	}
	Font.Size = bTitle ? Theme.TitleFontSize : Theme.BodyFontSize;
	Text->SetFont(Font);
	Text->SetColorAndOpacity(bMuted ? Theme.Muted : Theme.Foreground);

	if (UVerticalBoxSlot* VerticalSlot = Cast<UVerticalBoxSlot>(Parent.AddChild(Text)))
	{
		VerticalSlot->SetPadding(FMargin(0.f, 0.f, 0.f, bTitle ? 12.f : 6.f));
	}
	return Text;
}

void PDStationUI::FillMembers(UWidgetTree& Tree, UVerticalBox& List, const UPDUITheme& Theme, const TArray<FPDStationMemberView>& Members, bool bExitVote)
{
	List.ClearChildren();
	for (const FPDStationMemberView& Member : Members)
	{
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

		UCommonTextBlock* Line = AddText(Tree, List, Theme, FText::Format(UPDStationViewModel::Text(TEXT("Station.Member.Format")), Args));
		const bool bRejected = bExitVote && !Member.bLeaving && Member.ExitVoteResponse == EPDStationExitVoteResponse::Disagree;
		Line->SetColorAndOpacity(bRejected ? Theme.Negative : bPositive ? Theme.Foreground : Theme.Muted);
	}
}
