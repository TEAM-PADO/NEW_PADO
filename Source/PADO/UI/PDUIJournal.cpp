#include "UI/PDUISubsystem.h"
#include "UI/Journal/PDJournalWidget.h"
#include "UI/Journal/PDJournalViewModel.h"
#include "UI/Journal/PDQuestFeedbackWidget.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/Station/PDStationHUDWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "NPC/PDServiceNPC.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "Engine/LocalPlayer.h"
#include "InputCoreTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"

bool UPDUISubsystem::OpenJournal(FName FocusRecord)
{
	if (!IsInStation() || (ServiceScreen.IsValid() && ServiceScreen->IsActivated())) return false;
	// Retain legacy shortcuts, routing an actual record to its NPC page.
	if(FocusRecord.IsNone()) return false;
	const auto* PC=GetLocalPlayer()->GetPlayerController(GetWorld());
	const auto* Services=PC?PC->FindComponentByClass<UPDServiceComponent>():nullptr;
	const auto* Table=Services?Services->GetServiceQuests():nullptr;
	const auto* Quest=Table?Table->FindRow<FPDServiceQuestData>(FocusRecord,TEXT("Quest shortcut"),false):nullptr;
	const auto* Commands=ServiceCommands.Get();
	if(!Quest || !Commands) return false;
	for(TActorIterator<APDServiceNPC> It(GetWorld());It;++It)
		if(It->ActorHasTag(TEXT("PD.Station.MenuService")) && It->GetDataHandle().RowName==Quest->NpcId && Commands->CanAccessService(**It))
		{OpenStationQuest(Quest->NpcId,FocusRecord);return true;}
	return false;
}
void UPDUISubsystem::RestoreStationServiceBookmark(FName NpcId,const FPDNPCMenuBookmark& Bookmark)
{
	if (!IsInStation() || NpcId.IsNone()) return;
	const TWeakObjectPtr<UWorld> Original(GetWorld());
	GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this,[this,Original,NpcId,Bookmark]
	{
		auto* Commands=ServiceCommands.Get();
		if (!Original.IsValid() || Original.Get()!=GetWorld() || !IsInStation() || !Commands || Commands->IsStationServiceLocked()) return;
		for (TActorIterator<APDServiceNPC> It(GetWorld());It;++It)
			if (It->ActorHasTag(TEXT("PD.Station.MenuService")) && It->GetDataHandle().RowName==NpcId && Commands->CanAccessService(**It))
			{StationReturnNPC=*It;StationReturnBookmark=Bookmark;bStationServiceReturnPending=true;Commands->RequestOpenStationService(NpcId);return;}
	}));
}
bool UPDUISubsystem::DismissQuestNotice()
{
	auto* Notice=PrimaryLayout ? Cast<UPDQuestFeedbackWidget>(PrimaryLayout->GetWidgetFromName(TEXT("QuestFeedback"))) : nullptr;
	return Notice && Notice->DismissAcceptedNotice();
}
bool UPDUISubsystem::HandleJournalShortcut(FKey Key)
{
	if (Key!=EKeys::Enter) return false;
	if (FSlateApplication::IsInitialized())
		if (const auto Focus=FSlateApplication::Get().GetUserFocusedWidget(GetLocalPlayer()->GetControllerId());Focus.IsValid() && Focus->GetTypeAsString().Contains(TEXT("EditableText"))) return false;
	if (DismissQuestNotice()) return true;
	for (const auto& Value:ViewModels) if (const auto* Model=Cast<UPDJournalViewModel>(Value.Get()))
	{
		const FName Id=Model->GetShortcutQuest();if (!Id.IsNone()) return OpenJournal(Id);
	}
	return false;
}
