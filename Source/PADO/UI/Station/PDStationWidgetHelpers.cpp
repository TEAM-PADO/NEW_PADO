// Copyright PADO. All Rights Reserved.

#include "UI/Station/PDStationWidgetHelpers.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/PanelSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"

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

void PDStationUI::FillMembers(UWidgetTree& Tree, UVerticalBox& List, const UPDUITheme& Theme, const TArray<FPDStationMemberView>& Members, bool bSettlement)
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

		// 출격 준비와 복귀 후 교환 완료를 별도 화면 상태로 표시한다.
		const TCHAR* StateKey = Member.bLeaving ? TEXT("Station.Member.Leaving")
			: bSettlement ? (Member.bExchangeComplete ? TEXT("Station.Settlement.MemberDone") : TEXT("Station.Settlement.MemberWaiting"))
			: Member.bReady ? TEXT("Station.Member.Ready") : TEXT("Station.Member.NotReady");
		FFormatNamedArguments Args;
		Args.Add(TEXT("Name"), Member.Name);
		Args.Add(TEXT("Tags"), Tags);
		Args.Add(TEXT("State"), UPDStationViewModel::Text(StateKey));
		Args.Add(TEXT("Exchange"), FText::GetEmpty());

		UCommonTextBlock* Line = AddText(Tree, List, Theme, FText::Format(UPDStationViewModel::Text(TEXT("Station.Member.Format")), Args));
		Line->SetColorAndOpacity(Member.bReady ? Theme.Foreground : Theme.Muted);
	}
}
