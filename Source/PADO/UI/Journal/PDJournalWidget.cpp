#include "UI/Journal/PDJournalWidget.h"
#include "UI/Journal/PDJournalViewModel.h"
#include "UI/Journal/PDQuestPresentation.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/NPC/Widget/PDNPCServiceItemWidget.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/Station/PDStationHUDWidget.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "CommonTextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Components/PanelWidget.h"
#include "Components/VerticalBox.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/DataTable.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "UObject/ConstructorHelpers.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"
#include "InputCoreTypes.h"

UPDJournalWidget::UPDJournalWidget(const FObjectInitializer& Initializer):Super(Initializer)
{
	bIsBackHandler=true;bApplyUITheme=false;InputMode=EPDUIInputMode::Menu;SetIsFocusable(true);
	static ConstructorHelpers::FClassFinder<UPDButtonBase> Cards(TEXT("/Game/PADO/UI/Journal/WBP_JournalRecordCard"));RecordCardClass=Cards.Class;
	static ConstructorHelpers::FClassFinder<UPDButtonBase> Rows(TEXT("/Game/PADO/UI/Station/Controls/WBP_StationNavigation"));RecordRowClass=Rows.Class;
	static ConstructorHelpers::FClassFinder<UPDNPCServiceItemWidget> Rewards(TEXT("/Game/PADO/UI/Journal/WBP_JournalReward"));RewardClass=Rewards.Class;
	static ConstructorHelpers::FObjectFinder<UDataTable> Quests(TEXT("/Game/PADO/NPC/DT_ServiceQuests.DT_ServiceQuests"));QuestTableForCooking=Quests.Object;
	static ConstructorHelpers::FObjectFinder<UDataTable> NPCs(TEXT("/Game/PADO/NPC/DT_NPCs.DT_NPCs"));NPCTableForCooking=NPCs.Object;
}
TSubclassOf<UPDJournalWidget> UPDJournalWidget::GetPresentationClass()
{
	return LoadClass<UPDJournalWidget>(nullptr,TEXT("/Game/PADO/UI/Journal/WBP_JournalLayout.WBP_JournalLayout_C"));
}
TSharedRef<SWidget> UPDJournalWidget::RebuildWidget()
{
	PDUIAuthored::Install(*this,TEXT("/Game/PADO/UI/Journal/WBP_JournalLayout.WBP_JournalLayout_C"));return Super::RebuildWidget();
}
void UPDJournalWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if(!bCapturedStoryArtwork) if(auto* Image=Cast<UImage>(GetWidgetFromName(TEXT("JournalStoryImage"))))
		{StoryArtworkFallback=Image->GetBrush();bCapturedStoryArtwork=true;}
	if(!bCapturedPagesAppearance) if(auto* JournalPages=GetWidgetFromName(TEXT("JournalPages"))){AuthoredPagesTranslation=JournalPages->GetRenderTransform().Translation;AuthoredPagesOpacity=JournalPages->GetRenderOpacity();bCapturedPagesAppearance=true;}
	if (auto* Player=GetOwningLocalPlayer()) if (auto* UI=Player->GetSubsystem<UPDUISubsystem>()) Model=UI->FindOrCreateViewModel<UPDJournalViewModel>();
	if (Model) {JournalHandle=Model->OnJournalChanged.AddUObject(this,&ThisClass::Refresh);Model->Refresh();}
	const auto Bind=[this](const TCHAR* Name,TFunction<void()> Action)
	{
		if (auto* Button=PDUIAuthored::Find<UPDButtonBase>(*this,Name))
		{
			Button->OnClicked().RemoveAll(this);
			Button->OnClicked().AddWeakLambda(this,[Action=MoveTemp(Action)]{Action();});
		}
	};
	Bind(TEXT("JournalBack"),[this]{NativeOnHandleBackAction();});
	Bind(TEXT("JournalHome"),[this]{NavigateStation(false);});Bind(TEXT("JournalTraders"),[this]{NavigateStation(true);});
	Bind(TEXT("JournalTab"),[this]{Overview();});Bind(TEXT("JournalActive"),[this]{SetFilter(false);});Bind(TEXT("JournalCompleted"),[this]{SetFilter(true);});
	Bind(TEXT("CompletionConfirm"),[this]{Finish();});Refresh();
}
void UPDJournalWidget::NativeDestruct() {if (Model)Model->OnJournalChanged.Remove(JournalHandle);JournalHandle.Reset();Super::NativeDestruct();}
void UPDJournalWidget::NativeOnActivated() {Super::NativeOnActivated();TransitionAge=0;}
void UPDJournalWidget::NativeTick(const FGeometry& Geometry,float Delta)
{
	Super::NativeTick(Geometry,Delta);TransitionAge+=Delta;
	if(auto* JournalPages=GetWidgetFromName(TEXT("JournalPages"))) {const float Alpha=FMath::Clamp(TransitionAge/FMath::Max(UE_SMALL_NUMBER,EntranceSeconds),0.f,1.f);JournalPages->SetRenderOpacity(AuthoredPagesOpacity*Alpha);JournalPages->SetRenderTranslation(AuthoredPagesTranslation+EntranceOffset*(1-Alpha)*(1-Alpha));}
}
void UPDJournalWidget::SetReturnContext(FName Id,const FPDNPCMenuBookmark& Bookmark) {ReturnNPC=Id;ReturnBookmark=Bookmark;bFinished=false;bCompletion=false;bStationNavigation=false;bDetail=false;}
void UPDJournalWidget::OpenRecord(FName Id)
{
	FPDJournalEntry Entry;
	if (Model && !Id.IsNone() && Model->GetEntry(Id,Entry)) {bCompletedFilter=Entry.bCompleted;bDetail=true;SelectedId=Id;}
	Refresh();
}
void UPDJournalWidget::PresentCompletion(const FPDJournalEntry& Entry,UPDNPCTradeWidget* Source)
{
	Completion=Entry;CompletionSource=Source;bCompletion=true;bFinished=false;Refresh();
	if (auto* Button=GetWidgetFromName(TEXT("CompletionConfirm"))) Button->SetFocus();
}
void UPDJournalWidget::SetLabel(const TCHAR* Name,const FText& Text)
{
	if (auto* Block=PDUIAuthored::Find<UCommonTextBlock>(*this,Name)) Block->SetText(Text);
}
void UPDJournalWidget::FillItems(UPanelWidget* Parent,const TArray<FPDServiceQuestItem>& Items,bool bUnlocks)
{
	if (!Parent) return;Parent->ClearChildren();const auto* PC=GetOwningPlayer();
	const auto* Bag=PC && PC->PlayerState?PC->PlayerState->FindComponentByClass<UPDInventoryComponent>():nullptr;
	const auto* Catalog=Bag?Bag->GetCatalog():nullptr;if (!Catalog || !RewardClass) return;
	for (const auto& Item:Items)
	{
		const auto* Definition=Catalog->FindDefinition(FGameplayTag::RequestGameplayTag(Item.ItemId,false));if (!Definition) continue;
		auto* Card=CreateWidget<UPDNPCServiceItemWidget>(this,RewardClass);Parent->AddChild(Card);Card->Configure(*Definition,bUnlocks?NSLOCTEXT("PADO.Journal","RecipeUnlocked","해금"):FText::AsNumber(Item.Count));
	}
}
void UPDJournalWidget::Refresh()
{
	for (const auto* Name:{TEXT("JournalFilters"),TEXT("JournalHint")})
		if (auto* Part=GetWidgetFromName(Name)) Part->SetVisibility(bCompletion?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);
	const auto* Player=GetOwningLocalPlayer();const auto* UI=Player?Player->GetSubsystem<UPDUISubsystem>():nullptr;
	for (const auto* Name:{TEXT("JournalHome"),TEXT("JournalTraders")})
		if (auto* Button=GetWidgetFromName(Name)) Button->SetVisibility(UI && UI->IsInStation()?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);
	if (auto* Backdrop=GetWidgetFromName(TEXT("JournalBackdrop"))) Backdrop->SetVisibility(bCompletion?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
	if (auto* Header=GetWidgetFromName(TEXT("JournalHeader"))) Header->SetVisibility(bCompletion?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);
	if(auto* Tab=PDUIAuthored::Find<UPDButtonBase>(*this,TEXT("JournalTab"))){Tab->SetIsSelectable(true);Tab->SetIsSelected(true,false);}
	auto* JournalPages=PDUIAuthored::Find<UWidgetSwitcher>(*this,TEXT("JournalPages"));if (!JournalPages) return;
	JournalPages->SetActiveWidgetIndex(bCompletion?2:bDetail?1:0);
	if (bCompletion)
	{
		SetLabel(TEXT("CompletionTitle"),Completion.Title);FillItems(PDUIAuthored::Find<UPanelWidget>(*this,TEXT("CompletionRewards")),Completion.Rewards);
		SetLabel(TEXT("CompletionMoney"),Completion.RewardMoney>0 ? FText::Format(NSLOCTEXT("PADO.Quest","MoneyReward","◇ {0}"),FText::AsNumber(Completion.RewardMoney)) : FText::GetEmpty());return;
	}
	Entries=Model?(bCompletedFilter?Model->GetCompletedEntries():Model->GetActiveEntries()):TArray<FPDJournalEntry>();
	SetLabel(TEXT("JournalCount"),FText::Format(NSLOCTEXT("PADO.Journal","RecordCount","{0}개 기록"),Entries.Num()));
	for (const auto& Pair:{TPair<const TCHAR*,bool>(TEXT("JournalActive"),!bCompletedFilter),TPair<const TCHAR*,bool>(TEXT("JournalCompleted"),bCompletedFilter)})
		if(auto* Button=PDUIAuthored::Find<UPDButtonBase>(*this,Pair.Key)) {Button->SetIsSelectable(true);Button->SetIsSelected(Pair.Value,false);}
	if (auto* Empty=GetWidgetFromName(TEXT("JournalEmpty"))) Empty->SetVisibility(Entries.IsEmpty()?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
	SetLabel(TEXT("JournalEmpty"),bCompletedFilter?NSLOCTEXT("PADO.Journal","NoCompleted","완료한 의뢰가 없습니다.\n의뢰를 완료하면 여기에 기록됩니다."):NSLOCTEXT("PADO.Journal","NoActive","진행 중인 의뢰가 없습니다.\n상인에게서 새 의뢰를 수락하세요."));
	if (auto* Grid=PDUIAuthored::Find<UPanelWidget>(*this,TEXT("JournalOverviewGrid")))
	{
		Grid->ClearChildren();if (RecordCardClass) for (const auto& Entry:Entries)
		{
			auto* Card=CreateWidget<UPDButtonBase>(this,RecordCardClass);Grid->AddChild(Card);
			if (auto* Title=Cast<UCommonTextBlock>(Card->GetWidgetFromName(TEXT("RecordTitle")))) Title->SetText(Entry.Title);
			if(auto* Image=Cast<UImage>(Card->GetWidgetFromName(TEXT("RecordImage"))))
				PDQuestPresentation::SetArtwork(*Image,Entry.Artwork.LoadSynchronous(),Image->GetBrush());
			Card->OnClicked().AddWeakLambda(this,[this,Id=Entry.Id]{Select(Id);});
		}
	}
	if (!bDetail) return;
	if (!Entries.ContainsByPredicate([this](const auto& Entry){return Entry.Id==SelectedId;})) SelectedId=Entries.IsEmpty()?NAME_None:Entries[0].Id;
	if (auto* List=PDUIAuthored::Find<UVerticalBox>(*this,TEXT("JournalRecordList")))
	{
		List->ClearChildren();if (RecordRowClass) for (const auto& Entry:Entries)
		{
			auto* Button=CreateWidget<UPDButtonBase>(this,RecordRowClass);List->AddChildToVerticalBox(Button);Button->SetButtonText(Entry.Title);
			Button->SetIsSelectable(true);Button->SetIsSelected(SelectedId==Entry.Id,false);Button->OnClicked().AddWeakLambda(this,[this,Id=Entry.Id]{Select(Id);});
		}
	}
	FPDJournalEntry Entry;if (!Model || !Model->GetEntry(SelectedId,Entry)) {bDetail=false;JournalPages->SetActiveWidgetIndex(0);return;}
	SetLabel(TEXT("JournalTitle"),Entry.Title);SetLabel(TEXT("JournalGiver"),Entry.Giver);SetLabel(TEXT("JournalStory"),Entry.Story);
	if(auto* Image=Cast<UImage>(GetWidgetFromName(TEXT("JournalStoryImage"))))
		PDQuestPresentation::SetArtwork(*Image,Entry.Artwork.LoadSynchronous(),StoryArtworkFallback);
	SetLabel(TEXT("JournalMoneyReward"),Entry.RewardMoney>0 ? FText::Format(NSLOCTEXT("PADO.Quest","MoneyReward","◇ {0}"),FText::AsNumber(Entry.RewardMoney)) : FText::GetEmpty());
	FString Goals;for (int32 Index=0;Index<Entry.Objectives.Num();++Index)
	{
		if (!Goals.IsEmpty()) Goals+=TEXT("\n\n");Goals+=Entry.bCompleted?TEXT("완료 · "):TEXT("•  ");Goals+=Entry.Objectives[Index].ToString();
		if (Entry.Evaluation.Goals.IsValidIndex(Index))
		{
			const auto& Goal=Entry.Evaluation.Goals[Index];
			Goals+=Goal.bKnown?FString::Printf(TEXT("  %d / %d"),Goal.Current,Goal.Required):FString::Printf(TEXT("  - / %d"),Goal.Required);
		}
	}
	SetLabel(TEXT("JournalGoals"),FText::FromString(Goals));SetLabel(TEXT("JournalState"),Entry.bCompleted?NSLOCTEXT("PADO.Journal","Completed","완료"):Entry.bGoalsMet?NSLOCTEXT("PADO.Journal","GoalsMet","목표 달성 · 보상 수령 대기"):NSLOCTEXT("PADO.Journal","InProgress","진행 중"));
	if(auto* StateLabel=GetWidgetFromName(TEXT("JournalState")))StateLabel->SetToolTipText(PDQuestPresentation::SubmissionReason(Entry.Evaluation));
	FillItems(PDUIAuthored::Find<UPanelWidget>(*this,TEXT("JournalRewards")),Entry.Rewards);
	TArray<FPDServiceQuestItem> Unlocks;for (FName Id:Entry.UnlockItems){auto& Item=Unlocks.AddDefaulted_GetRef();Item.ItemId=Id;Item.Count=1;}
	FillItems(PDUIAuthored::Find<UPanelWidget>(*this,TEXT("JournalUnlocks")),Unlocks,true);
	if (auto* Section=GetWidgetFromName(TEXT("JournalUnlockSection"))) Section->SetVisibility(Unlocks.IsEmpty()?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);
}
void UPDJournalWidget::Select(FName Id) {SelectedId=Id;bDetail=true;TransitionAge=0;Refresh();}
void UPDJournalWidget::SetFilter(bool bCompleted) {bCompletedFilter=bCompleted;SelectedId=NAME_None;Refresh();}
void UPDJournalWidget::Overview() {bDetail=false;Refresh();}
bool UPDJournalWidget::HandleScreenBackAction() {if (bCompletion)Finish();else if(bDetail)Overview();else Finish();return true;}
FReply UPDJournalWidget::NativeOnPreviewKeyDown(const FGeometry& G,const FKeyEvent& Event)
{
	if (Event.GetKey()==EKeys::Escape || HasTextInputFocus()) return Super::NativeOnPreviewKeyDown(G,Event);
	if (bCompletion && (Event.GetKey()==EKeys::Enter || Event.GetKey()==EKeys::E)) {Finish();return FReply::Handled();}
	if (!bCompletion && bDetail && !Entries.IsEmpty() && (Event.GetKey()==EKeys::Q || Event.GetKey()==EKeys::E))
	{
		int32 Index=Entries.IndexOfByPredicate([this](const auto& Entry){return Entry.Id==SelectedId;});Select(Entries[(FMath::Max(0,Index)+(Event.GetKey()==EKeys::E?1:Entries.Num()-1))%Entries.Num()].Id);return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(G,Event);
}
UWidget* UPDJournalWidget::NativeGetDesiredFocusTarget() const {return GetWidgetFromName(bCompletion?TEXT("CompletionConfirm"):TEXT("JournalTab"));}
void UPDJournalWidget::Finish() {if (bFinished)return;bFinished=true;DeactivateWidget();}
void UPDJournalWidget::NavigateStation(bool bTraders)
{
	bStationNavigation=true;bFinished=true;DeactivateWidget();
	if (auto* Player=GetOwningLocalPlayer()) if (auto* UI=Player->GetSubsystem<UPDUISubsystem>())
		if (const auto* Layout=UI->GetPrimaryLayout()) if (auto* Stack=Layout->GetLayerStack(EPDUILayer::GameMenu))
		{
			for (auto* Window:Stack->GetWidgetList()) if (auto* Inventory=Cast<UPDInventoryScreenWidget>(Window)) Inventory->OnDeactivated().RemoveAll(UI);
			Stack->ClearWidgets();
		}
	for (TObjectIterator<UPDStationHUDWidget> It;It;++It) if(It->GetOwningPlayer()==GetOwningPlayer() && It->IsActivated()) {It->ShowStationSection(bTraders);break;}
}
void UPDJournalWidget::NativeOnDeactivated()
{
	Super::NativeOnDeactivated();
	if (bCompletion && bFinished)
	{
		if (auto* Source=CompletionSource.Get()) Source->AcknowledgeQuestCompletion();CompletionSource.Reset();return;
	}
	if (bFinished && !bStationNavigation && !ReturnNPC.IsNone())
		if (auto* Player=GetOwningLocalPlayer()) if (auto* UI=Player->GetSubsystem<UPDUISubsystem>()) UI->RestoreStationServiceBookmark(ReturnNPC,ReturnBookmark);
}
