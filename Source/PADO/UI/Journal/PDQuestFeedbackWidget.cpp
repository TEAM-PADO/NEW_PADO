#include "UI/Journal/PDQuestFeedbackWidget.h"
#include "UI/Journal/PDJournalViewModel.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/PDUISubsystem.h"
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
	PaintToast(TEXT("AcceptedToast"),100,4.5f);PaintToast(TEXT("ProgressToast"),100,3.f);
	PaintToast(TEXT("ServiceToast"),100,2.6f);
}
void UPDQuestFeedbackWidget::NativeDestruct()
{
	if(Model)Model->OnFeedback.Remove(FeedbackHandle);FeedbackHandle.Reset();
	if(ServiceRequests)ServiceRequests->OnPresentationComplete.Remove(ServiceHandle);
	ServiceHandle.Reset();ServiceRequests=nullptr;
	ServiceQueue.Reset();ServiceAge=100.f;
	Super::NativeDestruct();
}
void UPDQuestFeedbackWidget::Feedback(const FPDQuestFeedback& Event)
{
	const auto Label=[this](const TCHAR* Name,const FText& Value){if(auto* Text=PDUIAuthored::Find<UCommonTextBlock>(*this,Name))Text->SetText(Value);};
	if (Event.Kind==EPDQuestFeedbackKind::Accepted)
	{
		Label(TEXT("AcceptedTitle"),Event.Entry.Title);AcceptedAge=0;return;
	}
	if (Event.Kind!=EPDQuestFeedbackKind::Progress) return;
	if (ProgressAge<3.f && (CurrentProgress.Entry.Id!=Event.Entry.Id || CurrentProgress.ObjectiveItem!=Event.ObjectiveItem))
	{
		if (auto* Queued=ProgressQueue.FindByPredicate([&Event](const auto& Item){return Item.Entry.Id==Event.Entry.Id && Item.ObjectiveItem==Event.ObjectiveItem;}))*Queued=Event;
		else if (ProgressQueue.Num()<8) ProgressQueue.Add(Event);return;
	}
	const bool bUpdate=ProgressAge<3.f;CurrentProgress=Event;ProgressAge=bUpdate?.18f:0.f;
	Label(TEXT("ProgressTitle"),Event.Entry.Title);Label(TEXT("ProgressObjective"),Event.Objective);
	Label(TEXT("ProgressCount"),FText::Format(NSLOCTEXT("PADO.Journal","ProgressCount","{0}/{1}"),Event.Count,Event.Required));
}
void UPDQuestFeedbackWidget::PaintToast(const TCHAR* Name,float Age,float Duration)
{
	auto* Panel=GetWidgetFromName(Name);if (!Panel) return;
	Panel->SetVisibility(Age<Duration?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
	const float In=FMath::Clamp(Age/.18f,0.f,1.f);const float Out=FMath::Clamp((Duration-Age)/.25f,0.f,1.f);
	Panel->SetRenderOpacity(FMath::Min(In,Out));Panel->SetRenderTranslation(FVector2D(0,-16*(1-In*In*(3-2*In))));
}
void UPDQuestFeedbackWidget::NativeTick(const FGeometry& Geometry,float Delta)
{
	Super::NativeTick(Geometry,Delta);RefreshRemaining-=Delta;
	if (RefreshRemaining<=0) {if(Model)Model->Refresh();RefreshRemaining=.1f;}
	AcceptedAge+=Delta;ProgressAge+=Delta;
	if (ProgressAge>=3.f && !ProgressQueue.IsEmpty()) {const auto Next=ProgressQueue[0];ProgressQueue.RemoveAt(0);Feedback(Next);}
	PaintToast(TEXT("AcceptedToast"),AcceptedAge,4.5f);PaintToast(TEXT("ProgressToast"),ProgressAge,3.f);
	ServiceAge+=Delta;
	if(ServiceAge>=2.6f && !ServiceQueue.IsEmpty()) ShowNextServiceToast();
	PaintToast(TEXT("ServiceToast"),ServiceAge,2.6f);
}
