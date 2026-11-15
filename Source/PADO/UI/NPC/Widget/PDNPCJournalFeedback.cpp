#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCServicePages.h"
#include "UI/Journal/PDJournalViewModel.h"
#include "UI/Journal/PDJournalWidget.h"
#include "UI/PDUISubsystem.h"
#include "UI/NPC/Widget/PDNPCMenuBookmark.h"
#include "Engine/LocalPlayer.h"

void UPDNPCTradeWidget::InitializeJournalFeedback()
{
	ShutdownJournalFeedback();if(auto* Player=GetOwningLocalPlayer())if(auto* UI=Player->GetSubsystem<UPDUISubsystem>())
	{
		JournalModel=UI->FindOrCreateViewModel<UPDJournalViewModel>();
		JournalFeedbackHandle=JournalModel->OnFeedback.AddUObject(this,&ThisClass::HandleJournalFeedback);
	}
}
void UPDNPCTradeWidget::ShutdownJournalFeedback()
{
	if(auto* Model=JournalModel.Get())Model->OnFeedback.Remove(JournalFeedbackHandle);JournalModel.Reset();JournalFeedbackHandle.Reset();
}
void UPDNPCTradeWidget::HandleJournalFeedback(const FPDQuestFeedback& Feedback)
{
	if(Feedback.Kind!=EPDQuestFeedbackKind::Completed || !IsActivated() || IsDialogShown() || GetActiveTab()!=EPDServiceTab::Quest)return;
	if(auto* Player=GetOwningLocalPlayer())if(auto* UI=Player->GetSubsystem<UPDUISubsystem>())
		if(auto* Popup=Cast<UPDJournalWidget>(UI->PushWidgetToLayer(EPDUILayer::Modal,UPDJournalWidget::GetPresentationClass())))Popup->PresentCompletion(Feedback.Entry,this);
}
void UPDNPCTradeWidget::AcknowledgeQuestCompletion() {if(ServiceQuestPage)ServiceQuestPage->AcknowledgeCompletion();}
void UPDNPCQuestPage::CaptureMenuBookmark(FPDNPCMenuBookmark& Bookmark) const {Bookmark.OfferId=SelectedServiceQuest;}
void UPDNPCQuestPage::RestoreMenuBookmark(const FPDNPCMenuBookmark& Bookmark) {SelectQuest(Bookmark.OfferId);}
void UPDNPCQuestPage::AcknowledgeCompletion()
{
	CompletedPresentation=NAME_None;SelectedServiceQuest=NAME_None;bSelectedQuestWasAccepted=false;Refresh();NotifyPresentationChanged();
}
