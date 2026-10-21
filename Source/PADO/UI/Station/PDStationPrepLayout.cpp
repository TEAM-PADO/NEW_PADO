#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/PDStationChoiceButton.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "UI/Station/PDStationWidgetHelpers.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"

namespace PDPrep
{
	FText Text(const TCHAR* Key) { return UPDStationViewModel::Text(Key); }
	FSlateBrush Art(int32 Index)
	{
		FSlateBrush Brush;
		Brush.SetResourceObject(LoadObject<UTexture2D>(nullptr,TEXT("/Game/PADO/UI/Station/T_StationPrepAtlas.T_StationPrepAtlas")));
		Brush.ImageSize=FVector2D(512,512); Brush.DrawAs=ESlateBrushDrawType::Image;
		const FVector2D Min((Index%3)/3.0,(Index/3)/2.0);
		Brush.SetUVRegion(FBox2D(Min,Min+FVector2D(1.0/3.0,.5)));
		return Brush;
	}
	UCommonTextBlock* Label(UWidgetTree& Tree, UPanelWidget& Parent, const FText& Value, bool bTitle=false)
	{
		return PDStationUI::AddText(Tree,Parent,*UPDUITheme::Get(),Value,NAME_None,bTitle);
	}
}

TArray<FPDStationCharacterOption> UPDStationPrepWidget::CharacterOptions() const
{
	if (ViewModel && !ViewModel->GetSelectionSnapshot().Characters.IsEmpty()) return ViewModel->GetSelectionSnapshot().Characters;
	TArray<FPDStationCharacterOption> Result;
	const TCHAR* Roles[]={TEXT("Disruption"),TEXT("Mobility"),TEXT("Detection"),TEXT("Support")};
	for (int32 Index=0;Index<4;++Index)
	{
		auto& Entry=Result.AddDefaulted_GetRef();
		const FString Prefix=FString(TEXT("Station.Character."))+Roles[Index];
		Entry.Name=PDPrep::Text(*(Prefix+TEXT(".Name"))); Entry.AbilityName=PDPrep::Text(*(Prefix+TEXT(".Ability")));
		Entry.Description=PDPrep::Text(*(Prefix+TEXT(".Description"))); Entry.Usage=PDPrep::Text(TEXT("Station.Character.Usage"));
		Entry.Portrait=PDPrep::Art(Index);
		// 표시용 4종에는 코어 ID를 임의로 부여하지 않는다.
	}
	return Result;
}

TArray<FPDStationRegionOption> UPDStationPrepWidget::RegionOptions() const
{
	TArray<FPDStationRegionOption> Result=ViewModel?ViewModel->GetRegions():TArray<FPDStationRegionOption>();
	for (auto& Region:Result)
	{
		// 기존 시안의 시청 그림은 실제 CityHall 키에만 사용한다. 다른 지역은 UI 설정에서 연결한다.
		if (!Region.Thumbnail.GetResourceObject() && Region.Id==TEXT("CityHall")) Region.Thumbnail=PDPrep::Art(4);
	}
	return Result;
}

UWidget* UPDStationPrepWidget::MakeAbilityTooltip(const FPDStationCharacterOption& Option)
{
	auto* Box=WidgetTree->ConstructWidget<UBorder>(); Box->SetBrushColor(UPDUITheme::Resolve(this)->Panel); Box->SetPadding(FMargin(18));
	auto* Size=WidgetTree->ConstructWidget<USizeBox>(); Size->SetWidthOverride(330); Box->SetContent(Size);
	auto* Body=WidgetTree->ConstructWidget<UVerticalBox>(); Size->SetContent(Body);
	PDPrep::Label(*WidgetTree,*Body,Option.AbilityName,true);
	PDPrep::Label(*WidgetTree,*Body,Option.Description);
	PDPrep::Label(*WidgetTree,*Body,Option.Usage);
	return Box;
}

void UPDStationPrepWidget::BuildPreparationLayout()
{
	const auto& Theme=*UPDUITheme::Resolve(this);
	PreparationRoot=WidgetTree->ConstructWidget<UOverlay>(); WidgetTree->RootWidget=PreparationRoot;
	auto* Dim=WidgetTree->ConstructWidget<UBorder>(); Dim->SetBrushColor(Theme.Dim);
	auto* DimSlot=PreparationRoot->AddChildToOverlay(Dim); DimSlot->SetHorizontalAlignment(HAlign_Fill); DimSlot->SetVerticalAlignment(VAlign_Fill);
	auto* Scale=WidgetTree->ConstructWidget<UScaleBox>(); Scale->SetStretch(EStretch::ScaleToFit);
	auto* ScaleSlot=PreparationRoot->AddChildToOverlay(Scale); ScaleSlot->SetHorizontalAlignment(HAlign_Fill); ScaleSlot->SetVerticalAlignment(VAlign_Fill);
	auto* Size=WidgetTree->ConstructWidget<USizeBox>(); Size->SetWidthOverride(1260); Size->SetHeightOverride(800); Scale->SetContent(Size);
	MainPanel=WidgetTree->ConstructWidget<UBorder>(); MainPanel->SetBrushColor(Theme.Panel); MainPanel->SetPadding(FMargin(26,20)); Size->SetContent(MainPanel);
	auto* Body=WidgetTree->ConstructWidget<UVerticalBox>(); MainPanel->SetContent(Body);
	auto* Header=WidgetTree->ConstructWidget<UHorizontalBox>(); Body->AddChildToVerticalBox(Header)->SetPadding(FMargin(0,0,0,12));
	auto* Title=PDPrep::Label(*WidgetTree,*Header,PDPrep::Text(TEXT("Station.Prep.Header")),true);
	CastChecked<UHorizontalBoxSlot>(Title->Slot)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	CloseButton=AddButton(*Header,PDPrep::Text(TEXT("Station.Button.Close")),false);
	if (CloseButton) CloseButton->OnClicked().AddUObject(this,&ThisClass::HandleCloseClicked);
	auto* Columns=WidgetTree->ConstructWidget<UHorizontalBox>(); Body->AddChildToVerticalBox(Columns)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	CharacterGrid=WidgetTree->ConstructWidget<UUniformGridPanel>(); CharacterGrid->SetSlotPadding(FMargin(5));
	auto* GridSlot=Columns->AddChildToHorizontalBox(CharacterGrid); GridSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); GridSlot->SetPadding(FMargin(0,0,18,0));
	auto* RightSize=WidgetTree->ConstructWidget<USizeBox>(); RightSize->SetWidthOverride(410); Columns->AddChildToHorizontalBox(RightSize);
	auto* Right=WidgetTree->ConstructWidget<UVerticalBox>(); RightSize->SetContent(Right);
	PDPrep::Label(*WidgetTree,*Right,PDPrep::Text(TEXT("Station.Region.Title")));
	auto* MapSize=WidgetTree->ConstructWidget<USizeBox>(); MapSize->SetHeightOverride(220); Right->AddChildToVerticalBox(MapSize)->SetPadding(FMargin(0,0,0,12));
	MapButton=CreateWidget<UPDStationChoiceButton>(this); MapSize->SetContent(MapButton);
	MapButton->OnClicked().AddUObject(this,&ThisClass::OpenRegionPicker);
	TeamCount=PDPrep::Label(*WidgetTree,*Right,PDPrep::Text(TEXT("Station.Team.Title")));
	MemberList=WidgetTree->ConstructWidget<UVerticalBox>(); Right->AddChildToVerticalBox(MemberList);
	auto* Space=WidgetTree->ConstructWidget<USpacer>(); Right->AddChildToVerticalBox(Space)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	SelectionHint=PDPrep::Label(*WidgetTree,*Right,PDPrep::Text(TEXT("Station.Character.Unavailable")));
	auto* ReadySize=WidgetTree->ConstructWidget<USizeBox>(); ReadySize->SetHeightOverride(54); Right->AddChildToVerticalBox(ReadySize);
	auto* ReadyRow=WidgetTree->ConstructWidget<UHorizontalBox>(); ReadySize->SetContent(ReadyRow);
	ReadyButton=AddButton(*ReadyRow,PDPrep::Text(TEXT("Station.Button.Ready")),true);
	if (ReadyButton) { CastChecked<UHorizontalBoxSlot>(ReadyButton->Slot)->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); ReadyButton->OnClicked().AddUObject(this,&ThisClass::HandleReadyClicked); }
	auto* CancelRow=WidgetTree->ConstructWidget<UHorizontalBox>(); Right->AddChildToVerticalBox(CancelRow);
	CancelReadyButton=AddButton(*CancelRow,PDPrep::Text(TEXT("Station.Button.Unready")),true);
	if (CancelReadyButton) CancelReadyButton->OnClicked().AddWeakLambda(this,[this]{if(ViewModel)ViewModel->RequestToggleReady();});
	auto* Footer=WidgetTree->ConstructWidget<UHorizontalBox>(); Body->AddChildToVerticalBox(Footer)->SetPadding(FMargin(0,12,0,0));
	StatusText=PDPrep::Label(*WidgetTree,*Footer,FText::GetEmpty()); CastChecked<UHorizontalBoxSlot>(StatusText->Slot)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	VoteEntryButton=AddButton(*Footer,PDPrep::Text(TEXT("Station.Vote.Start")),false);
	if(VoteEntryButton) VoteEntryButton->OnClicked().AddUObject(this,&ThisClass::HandleVoteEntryClicked);
	NoticeText=PDPrep::Label(*WidgetTree,*Body,FText::GetEmpty());
	BuildCharacterCards();
}

void UPDStationPrepWidget::BuildCharacterCards()
{
	if(!CharacterGrid) return;
	CharacterGrid->ClearChildren(); CharacterCards.Reset();
	const auto Options=CharacterOptions();
	for(int32 Index=0;Index<FMath::Max(6,Options.Num());++Index)
	{
		auto* Size=WidgetTree->ConstructWidget<USizeBox>(); Size->SetWidthOverride(244); Size->SetHeightOverride(292);
		CharacterGrid->AddChildToUniformGrid(Size,Index/3,Index%3);
		auto* Card=CreateWidget<UPDStationChoiceButton>(this); Size->SetContent(Card); CharacterCards.Add(Card);
		if(Options.IsValidIndex(Index))
		{
			const auto& Option=Options[Index]; Card->SetPresentation(Option.Portrait,Option.Name,Option.AbilityName); Card->SetToolTip(MakeAbilityTooltip(Option));
			Card->OnClicked().AddWeakLambda(this,[this,Id=Option.Id]{if(ViewModel)ViewModel->RequestSelection(EPDStationSelectionKind::Character,Id);});
		}
		else { Card->SetPresentation(PDPrep::Art(5),PDPrep::Text(TEXT("Station.Character.Slot")),FText::GetEmpty()); Card->SetIsEnabled(false); }
	}
}

void UPDStationPrepWidget::FillPreparationMembers()
{
	if(!MemberList || !ViewModel) return;
	MemberList->ClearChildren();
	const auto& Theme=*UPDUITheme::Resolve(this);
	const auto Options=CharacterOptions();
	for(const auto& Member:ViewModel->GetMembers())
	{
		auto* Size=WidgetTree->ConstructWidget<USizeBox>(); Size->SetHeightOverride(56); MemberList->AddChildToVerticalBox(Size)->SetPadding(FMargin(0,0,0,4));
		auto* Row=WidgetTree->ConstructWidget<UHorizontalBox>(); Size->SetContent(Row);
		const FName Id=ViewModel->GetCharacterId(Member.PlayerState);
		const auto* Character=Options.FindByPredicate([Id](const auto& Option){return !Id.IsNone() && Option.Id==Id;});
		auto* ImageSize=WidgetTree->ConstructWidget<USizeBox>(); ImageSize->SetWidthOverride(48); Row->AddChildToHorizontalBox(ImageSize)->SetPadding(FMargin(0,0,8,0));
		auto* Image=WidgetTree->ConstructWidget<UImage>(); Image->SetBrush(Character?Character->Portrait:PDPrep::Art(5)); ImageSize->SetContent(Image);
		auto* Info=WidgetTree->ConstructWidget<UVerticalBox>(); Row->AddChildToHorizontalBox(Info)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		FText Name=Member.Name;
		if(Member.bHost) Name=FText::Format(INVTEXT("{0} {1}"),Name,PDPrep::Text(TEXT("Station.Member.HostTag")));
		if(Member.bLocal) Name=FText::Format(INVTEXT("{0} {1}"),Name,PDPrep::Text(TEXT("Station.Member.YouTag")));
		auto* NameLabel=PDPrep::Label(*WidgetTree,*Info,Name);
		NameLabel->SetAutoWrapText(false); NameLabel->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis); NameLabel->SetToolTipText(Name);
		auto* Role=PDPrep::Label(*WidgetTree,*Info,Character?Character->Name:PDPrep::Text(TEXT("Station.Character.Unknown")));
		auto Font=Role->GetFont(); Font.Size=14; Role->SetFont(Font); Role->SetColorAndOpacity(Theme.Muted);
		auto* ReadySize=WidgetTree->ConstructWidget<USizeBox>(); ReadySize->SetWidthOverride(120);
		Row->AddChildToHorizontalBox(ReadySize)->SetVerticalAlignment(VAlign_Center);
		auto* ReadyBox=WidgetTree->ConstructWidget<UVerticalBox>(); ReadySize->SetContent(ReadyBox);
		auto* Ready=PDPrep::Label(*WidgetTree,*ReadyBox,PDPrep::Text(Member.bLeaving?TEXT("Station.Member.Leaving"):Member.bReady?TEXT("Station.Member.Ready"):TEXT("Station.Member.NotReady")));
		Ready->SetAutoWrapText(false); Ready->SetJustification(ETextJustify::Right);
		Ready->SetColorAndOpacity(Member.bReady&&!Member.bLeaving?Theme.Positive:Theme.Muted);
	}
}

void UPDStationPrepWidget::RefreshPreparation()
{
	if(!ViewModel || !CharacterGrid) return;
	if(RenderedSelectionRevision!=ViewModel->GetSelectionRevision())
	{
		RenderedSelectionRevision=ViewModel->GetSelectionRevision(); BuildCharacterCards();
		CloseRegionPicker();
	}
	const auto Options=CharacterOptions();
	const auto* Local=ViewModel->GetMembers().FindByPredicate([](const auto& Member){return Member.bLocal;});
	const FName Selected=ViewModel->GetCharacterId(Local?Local->PlayerState.Get():nullptr);
	for(int32 Index=0;Index<CharacterCards.Num();++Index)
		CharacterCards[Index]->SetConfirmed(Options.IsValidIndex(Index) && !Selected.IsNone() && Options[Index].Id==Selected);
	const auto Regions=RegionOptions();
	const FName RegionId=ViewModel->GetSelectedRegionId();
	const auto* Region=Regions.FindByPredicate([RegionId](const auto& Entry){return !RegionId.IsNone() && Entry.Id==RegionId;});
	MapButton->SetPresentation(Region?Region->Thumbnail:FSlateBrush(),Region?Region->Name:PDPrep::Text(TEXT("Station.Region.Waiting")),PDPrep::Text(ViewModel->IsLocalHost()?TEXT("Station.Region.Change"):TEXT("Station.Region.Browse")));
	MapButton->SetToolTipText(Region?Region->UnavailableReason:PDPrep::Text(TEXT("Station.Region.Waiting")));
	MapButton->SetIsEnabled(ViewModel->CanToggleReady());
	TeamCount->SetText(FText::Format(PDPrep::Text(TEXT("Station.Team.Count")),ViewModel->GetMembers().Num(),ViewModel->GetReadyCount()));
	SelectionHint->SetText(PDPrep::Text(ViewModel->IsSelectionPending()?TEXT("Station.Selection.Pending"):ViewModel->IsLocalReady()?TEXT("Station.Character.Locked"):ViewModel->CanSelectCharacter()?TEXT("Station.Character.Hover"):TEXT("Station.Character.Unavailable")));
	const bool bStart=ViewModel->IsLocalHost() && ViewModel->AreAllReady();
	if(ReadyButton)
	{
		auto Style=UPDUITheme::Resolve(this)->AccentButtonStyle;
		if(!Style) Style=LoadClass<UCommonButtonStyle>(nullptr,TEXT("/Game/PADO/UI/Settings/BP_PDSettingsAccentButtonStyle.BP_PDSettingsAccentButtonStyle_C"));
		if(Style) ReadyButton->SetStyle(Style);
		ReadyButton->SetButtonText(PDPrep::Text(bStart?TEXT("Station.Button.Depart"):ViewModel->IsLocalReady()?TEXT("Station.Button.Unready"):TEXT("Station.Button.Ready")));
		ReadyButton->SetIsEnabled(bStart?ViewModel->CanStartRaid():ViewModel->CanToggleReady());
	}
	if(CancelReadyButton)
	{
		CancelReadyButton->SetVisibility(bStart?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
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
	if(RegionPicker || !ViewModel || !ViewModel->CanToggleReady() || !PreparationRoot) return;
	MainPanel->SetIsEnabled(false);
	RegionPicker=WidgetTree->ConstructWidget<UBorder>(); RegionPicker->SetBrushColor(UPDUITheme::Resolve(this)->Dim); RegionPicker->SetPadding(FMargin(40));
	auto* PickerSlot=PreparationRoot->AddChildToOverlay(RegionPicker); PickerSlot->SetHorizontalAlignment(HAlign_Fill); PickerSlot->SetVerticalAlignment(VAlign_Fill);
	auto* Scale=WidgetTree->ConstructWidget<UScaleBox>(); Scale->SetStretch(EStretch::ScaleToFit); RegionPicker->SetContent(Scale);
	auto* Size=WidgetTree->ConstructWidget<USizeBox>(); Size->SetWidthOverride(780); Size->SetHeightOverride(590); Scale->SetContent(Size);
	auto* Panel=WidgetTree->ConstructWidget<UBorder>(); Panel->SetBrushColor(UPDUITheme::Resolve(this)->Panel); Panel->SetPadding(FMargin(24)); Size->SetContent(Panel);
	auto* Body=WidgetTree->ConstructWidget<UVerticalBox>(); Panel->SetContent(Body);
	PDPrep::Label(*WidgetTree,*Body,PDPrep::Text(TEXT("Station.Region.Picker")),true);
	if(!ViewModel->IsLocalHost()) PDPrep::Label(*WidgetTree,*Body,PDPrep::Text(TEXT("Station.Region.HostOnly")));
	auto* Scroll=WidgetTree->ConstructWidget<UScrollBox>(); Body->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	auto* List=WidgetTree->ConstructWidget<UVerticalBox>(); Scroll->AddChild(List);
	if(RegionOptions().IsEmpty()) PDPrep::Label(*WidgetTree,*List,PDPrep::Text(TEXT("Station.Region.Waiting")));
	for(const auto& Region:RegionOptions())
	{
		auto* CardSize=WidgetTree->ConstructWidget<USizeBox>(); CardSize->SetHeightOverride(245); List->AddChildToVerticalBox(CardSize)->SetPadding(FMargin(0,0,0,10));
		auto* Card=CreateWidget<UPDStationChoiceButton>(this); CardSize->SetContent(Card); RegionCards.Add(Card);
		const bool bCanChoose=ViewModel->CanSelectRegion() && Region.bAvailable && !Region.Id.IsNone();
		const FText Hint=!Region.UnavailableReason.IsEmpty()?Region.UnavailableReason:PDPrep::Text(ViewModel->IsLocalHost()?TEXT("Station.Region.Select"):TEXT("Station.Region.HostOnly"));
		Card->SetPresentation(Region.Thumbnail,Region.Name,Hint);
		Card->SetToolTipText(Hint);
		Card->SetConfirmed(Region.Id==ViewModel->GetSelectedRegionId());
		Card->SetIsEnabled(bCanChoose);
		Card->OnClicked().AddWeakLambda(this,[this,Id=Region.Id]{if(ViewModel && ViewModel->RequestSelection(EPDStationSelectionKind::Region,Id))CloseRegionPicker();});
	}
	auto* Buttons=WidgetTree->ConstructWidget<UHorizontalBox>(); Body->AddChildToVerticalBox(Buttons);
	auto* Back=AddButton(*Buttons,PDPrep::Text(TEXT("Station.Button.Close")),true);
	if(Back)
	{
		Back->OnClicked().AddUObject(this,&ThisClass::CloseRegionPicker);
		if(GetOwningPlayer() && GetOwningPlayer()->IsLocalController()) Back->SetFocus();
	}
}

void UPDStationPrepWidget::CloseRegionPicker()
{
	if(!RegionPicker) return;
	RegionPicker->RemoveFromParent(); RegionPicker=nullptr; RegionCards.Reset();
	if(MainPanel) MainPanel->SetIsEnabled(true);
	if(IsActivated() && MapButton && IsValid(GetOwningPlayer()) && GetOwningPlayer()->IsLocalController()) MapButton->SetFocus();
}
