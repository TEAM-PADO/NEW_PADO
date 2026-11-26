#include "UI/Journal/PDQuestFeedbackWidget.h"
#include "UI/Journal/PDJournalViewModel.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/PDUISubsystem.h"
#include "Item/Struct/PDItemInstance.h"
#include "Engine/LocalPlayer.h"
#include "CommonTextBlock.h"
#include "UObject/ConstructorHelpers.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"

UPDQuestFeedbackWidget::UPDQuestFeedbackWidget(const FObjectInitializer& Initializer):Super(Initializer)
{
	static ConstructorHelpers::FClassFinder<UUserWidget> Layout(TEXT("/Game/PADO/UI/Journal/WBP_QuestFeedbackLayout"));LayoutClass=Layout.Class;
}

TSharedRef<SWidget> UPDQuestFeedbackWidget::RebuildWidget()
{
	PDUIAuthored::Install(*this,TEXT("/Game/PADO/UI/Journal/WBP_QuestFeedbackLayout.WBP_QuestFeedbackLayout_C"));return Super::RebuildWidget();
}
void UPDQuestFeedbackWidget::NativeConstruct()
{
	Super::NativeConstruct();SetVisibility(ESlateVisibility::HitTestInvisible);
	if (auto* Player=GetOwningLocalPlayer()) if (auto* UI=Player->GetSubsystem<UPDUISubsystem>()) Model=UI->FindOrCreateViewModel<UPDJournalViewModel>();
	if (Model) FeedbackHandle=Model->OnFeedback.AddUObject(this,&ThisClass::Feedback);
	if (auto* Player=GetOwningLocalPlayer())
	{
		ServiceRequests=Player->GetSubsystem<UPDServiceRequestSubsystem>();
		ServiceHandle=ServiceRequests->OnPresentationComplete.AddUObject(this,&ThisClass::ServiceCompleted);
	}
	const auto& Theme = *UPDUITheme::Get();
	PaintToast(TEXT("AcceptedToast"),MAX_flt,Theme.AcceptedNoticeSeconds);PaintToast(TEXT("ProgressToast"),MAX_flt,Theme.ProgressNoticeSeconds);
	PaintToast(TEXT("ServiceToast"),MAX_flt,Theme.ServiceNoticeSeconds);
}
void UPDQuestFeedbackWidget::NativeDestruct()
{
	if(Model)Model->OnFeedback.Remove(FeedbackHandle);FeedbackHandle.Reset();
	if(ServiceRequests)ServiceRequests->OnPresentationComplete.Remove(ServiceHandle);
	ServiceHandle.Reset();ServiceRequests=nullptr;
	ServiceQueue.Reset();ServiceAge=MAX_flt;
	AcceptedAge=MAX_flt;
	bShowingQuestCompletion=false;
	Super::NativeDestruct();
}
void UPDQuestFeedbackWidget::Feedback(const FPDQuestFeedback& Event)
{
	const auto Label=[this](const TCHAR* Name,const FText& Value){if(auto* Text=PDUIAuthored::Find<UCommonTextBlock>(*this,Name))Text->SetText(Value);};
	if (Event.Kind==EPDQuestFeedbackKind::Accepted || Event.Kind==EPDQuestFeedbackKind::Completed)
	{
		bShowingQuestCompletion=Event.Kind==EPDQuestFeedbackKind::Completed;
		if (auto* Caption=GetWidgetFromName(TEXT("AcceptedLabel")))
			Caption->SetVisibility(bShowingQuestCompletion?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
		if (auto* Caption=GetWidgetFromName(TEXT("QuestToastCompletedLabel")))
			Caption->SetVisibility(bShowingQuestCompletion?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
		Label(TEXT("AcceptedTitle"),Event.Entry.Title);
		if (auto* Rewards=PDUIAuthored::Find<UCommonTextBlock>(*this,TEXT("QuestToastRewards")))
		{
			TArray<FText> Entries;
			if (bShowingQuestCompletion)
			{
				for (const auto& Reward : Event.Entry.Rewards)
				{
					FPDItemInstance Item;
					Item.ItemId=FGameplayTag::RequestGameplayTag(Reward.ItemId,false);
					Item.Quantity=Reward.Count;
					const auto* Definition=PDInventoryUI::FindDefinition(this,Item);
					Entries.Add(FText::Format(NSLOCTEXT("PADO.Journal","ToastItemReward","{0} ×{1}"),
						PDInventoryUI::GetDisplayName(Definition,Item),FText::AsNumber(Reward.Count)));
				}
				if (Event.Entry.RewardMoney>0)
					Entries.Add(FText::Format(NSLOCTEXT("PADO.Quest","MoneyReward","◇ {0}"),FText::AsNumber(Event.Entry.RewardMoney)));
			}
			Rewards->SetText(FText::Join(FText::AsCultureInvariant(TEXT("  ·  ")),Entries));
			Rewards->SetVisibility(Entries.IsEmpty()?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
		}
		AcceptedAge=0;
		return;
	}
	if (Event.Kind!=EPDQuestFeedbackKind::Progress) return;
	const auto& Theme = *UPDUITheme::Get();
	if (ProgressAge<Theme.ProgressNoticeSeconds && (CurrentProgress.Entry.Id!=Event.Entry.Id || CurrentProgress.ObjectiveItem!=Event.ObjectiveItem
		|| CurrentProgress.bMaterialObjective!=Event.bMaterialObjective))
	{
		if (auto* Queued=ProgressQueue.FindByPredicate([&Event](const auto& Item){return Item.Entry.Id==Event.Entry.Id && Item.ObjectiveItem==Event.ObjectiveItem && Item.bMaterialObjective==Event.bMaterialObjective;}))*Queued=Event;
		else if (ProgressQueue.Num()<8) ProgressQueue.Add(Event);return;
	}
	const bool bUpdate=ProgressAge<Theme.ProgressNoticeSeconds;CurrentProgress=Event;ProgressAge=bUpdate?Theme.NoticeFadeInSeconds:0.f;
	Label(TEXT("ProgressTitle"),Event.Entry.Title);Label(TEXT("ProgressObjective"),Event.Objective);
	const auto* Goal=Event.Entry.Evaluation.Goals.FindByPredicate([&](const auto& Value){return Value.Id==Event.ObjectiveItem && Value.bMaterial==Event.bMaterialObjective;});
	Label(TEXT("ProgressCount"),FText::Format(NSLOCTEXT("PADO.Journal","ProgressCount","{0}/{1}"),Goal?Goal->Current:Event.Count,Goal?Goal->Required:Event.Required));
}
bool UPDQuestFeedbackWidget::DismissAcceptedNotice()
{
	auto* Notice=GetWidgetFromName(TEXT("AcceptedToast"));
	if (bShowingQuestCompletion || !Notice || !Notice->IsVisible()) return false;
	AcceptedAge=MAX_flt;
	Notice->SetVisibility(ESlateVisibility::Collapsed);
	if (Model) Model->DismissShortcut();
	return true;
}
void UPDQuestFeedbackWidget::PaintToast(const TCHAR* Name,float Age,float Duration)
{
	auto* Panel=GetWidgetFromName(Name);if (!Panel) return;
	Panel->SetVisibility(Age<Duration?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
	const auto& Theme = *UPDUITheme::Get();
	const auto* Authored = AuthoredToastAppearance.Find(Panel);
	if (!Authored) Authored = &AuthoredToastAppearance.Add(Panel, FToastAppearance{Panel->GetRenderTransform().Translation, Panel->GetRenderOpacity()});
	const float In=Theme.NoticeFadeInSeconds>0.f?FMath::Clamp(Age/Theme.NoticeFadeInSeconds,0.f,1.f):1.f;
	const float Out=Theme.NoticeFadeOutSeconds>0.f?FMath::Clamp((Duration-Age)/Theme.NoticeFadeOutSeconds,0.f,1.f):1.f;
	Panel->SetRenderOpacity(Authored->Opacity*FMath::Min(In,Out));
	Panel->SetRenderTranslation(Authored->Translation+Theme.NoticeEntranceOffset*(1-In*In*(3-2*In)));
}
void UPDQuestFeedbackWidget::NativeTick(const FGeometry& Geometry,float Delta)
{
	Super::NativeTick(Geometry,Delta);RefreshRemaining-=Delta;
	if (RefreshRemaining<=0) {if(Model)Model->Refresh();RefreshRemaining=.1f;}
	AcceptedAge+=Delta;ProgressAge+=Delta;
	const auto& Theme = *UPDUITheme::Get();
	if (ProgressAge>=Theme.ProgressNoticeSeconds && !ProgressQueue.IsEmpty()) {const auto Next=ProgressQueue[0];ProgressQueue.RemoveAt(0);Feedback(Next);}
	PaintToast(TEXT("AcceptedToast"),AcceptedAge,Theme.AcceptedNoticeSeconds);PaintToast(TEXT("ProgressToast"),ProgressAge,Theme.ProgressNoticeSeconds);
	ServiceAge+=Delta;
	if(ServiceAge>=Theme.ServiceNoticeSeconds && !ServiceQueue.IsEmpty()) ShowNextServiceToast();
	PaintToast(TEXT("ServiceToast"),ServiceAge,Theme.ServiceNoticeSeconds);
}
