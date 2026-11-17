#include "UI/FrontEnd/PDFrontEndWidget.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "UI/Common/PDButtonBase.h"
#include "CommonTextBlock.h"

void UPDFrontEndWidget::RenderPresentation()
{
	const auto Text=[](const TCHAR* Key) { return UPDFrontEndViewModel::Text(Key); };
	const auto Set=[](UUserWidget& Owner,const FName Name,const FText& Value)
	{
		if (auto* Label=Cast<UCommonTextBlock>(Owner.GetWidgetFromName(Name))) Label->SetText(Value);
	};
	const auto Show=[](UWidget* Widget,const bool bVisible)
	{
		if (Widget) Widget->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	};
	for (int32 Index=0;Index<UPDFrontEndViewModel::MaxSlots;++Index)
	{
		auto* Button=FindButton(FName(*FString::Printf(TEXT("Button_Profile%d"),Index)));
		if (!Button || !Button->GetWidgetFromName(TEXT("Text_Index"))) continue;
		const auto* Entry=ViewModel ? ViewModel->Slots.FindByPredicate([Index](const auto& Candidate) { return Candidate.SlotIndex==Index; }) : nullptr;
		const bool bKnown=ViewModel && ViewModel->bSlotsKnown;
		const bool bOccupied=bKnown && Entry && Entry->bOccupied;
		Set(*Button,TEXT("Text_Index"),FText::AsNumber(Index+1));
		Button->SetButtonText(bKnown ? (bOccupied ? Entry->DisplayName : Text(TEXT("Slots.Empty"))) : Text(TEXT("Slots.Unknown")));
		FText Secondary=bKnown ? Text(TEXT("Slots.EmptyHint")) : ViewModel && ViewModel->bBusy ? Text(TEXT("Slots.Checking")) : FText::GetEmpty();
		if (bOccupied)
		{
			Secondary=Entry->bReadable
				? (Entry->LastSavedAtUtc>FDateTime::MinValue() ? FText::Format(Text(TEXT("Slots.LastSaved")),FText::AsDateTime(Entry->LastSavedAtUtc,EDateTimeStyle::Short,EDateTimeStyle::Short)) : Text(TEXT("Slots.NeverSaved")))
				: Text(TEXT("Slots.UnreadableHint"));
		}
		Set(*Button,TEXT("Text_Secondary"),Secondary);
		const bool bUnreadable=bOccupied && !Entry->bReadable;
		const bool bUnfinished=bOccupied && Entry->bHasUnfinishedRaid;
		Set(*Button,TEXT("Text_State"),Text(bUnreadable ? TEXT("Slots.UnreadableShort") : TEXT("Slots.UnfinishedShort")));
		Show(Button->GetWidgetFromName(TEXT("Text_State")),bUnreadable || bUnfinished);
	}
	for (const TCHAR* Name : {TEXT("Text_MultiSelectedData"),TEXT("Text_CreateSelectedData"),TEXT("Text_JoinSelectedData"),TEXT("Text_PasswordSelectedData")})
		Set(*this,Name,RootPage==TEXT("Main") && ViewModel && ViewModel->bProfileSelected ? FText::Format(Text(TEXT("Slots.SelectedData")),SelectedSlot+1) : Text(TEXT("Slots.CurrentData")));
	Show(GetWidgetFromName(TEXT("Text_AccessUnsupported")),ViewModel && !ViewModel->bSupportsFriendsPassword);
	Show(GetWidgetFromName(TEXT("Text_SlotsChecking")),!ViewModel || !ViewModel->bSlotsKnown);
	Set(*this,TEXT("Text_SlotsChecking"),Text(ViewModel && !ViewModel->bBusy ? TEXT("Slots.QueryFailedHint") : TEXT("Slots.Checking")));
	if (auto* Retry=GetWidgetFromName(TEXT("Button_SlotRefresh")))
		Retry->SetVisibility(ViewModel && !ViewModel->bSlotsKnown && !ViewModel->bBusy ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	Show(GetWidgetFromName(TEXT("Image_MenuShade")),bUseMenuBackground);
	const bool bHasResults=ViewModel && ViewModel->bSessionsKnown && !ViewModel->bBusy;
	Show(GetWidgetFromName(TEXT("Text_SessionCount")),bHasResults);
	if (bHasResults)
		Set(*this,TEXT("Text_SessionCount"),FText::Format(Text(TEXT("Session.CountHint")),ViewModel->GetFilteredSessions(DraftSessionSearch).Num()));
	const auto* Selected=ViewModel ? ViewModel->Sessions.FindByPredicate([this](const auto& Entry) { return Entry.SessionId==SelectedSession; }) : nullptr;
	Show(GetWidgetFromName(TEXT("Text_PasswordRoom")),Selected!=nullptr);
	if (Selected) Set(*this,TEXT("Text_PasswordRoom"),Selected->DisplayName);
}
