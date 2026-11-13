#include "UI/PDUISubsystem.h"
#include "UI/Journal/PDJournalWidget.h"
#include "UI/Journal/PDJournalViewModel.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/PDPrimaryLayoutWidget.h"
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

bool UPDUISubsystem::OpenJournal(FName FocusRecord)
{
	if (!IsGameplayWorld() || (ServiceScreen.IsValid() && ServiceScreen->IsBusy())) return false;
	const auto* Modal=PrimaryLayout?PrimaryLayout->GetLayerStack(EPDUILayer::Modal):nullptr;
	if (Modal && Modal->GetActiveWidget()) return false;
	const auto* Layer=PrimaryLayout?PrimaryLayout->GetLayerStack(EPDUILayer::GameMenu):nullptr;
	if (auto* Existing=Layer?Cast<UPDJournalWidget>(Layer->GetActiveWidget()):nullptr) {Existing->OpenRecord(FocusRecord);return true;}
	FName ReturnId;FPDNPCMenuBookmark Bookmark;
	if (auto* Screen=ServiceScreen.Get();Screen && Screen->IsActivated())
	{
		if (const auto* NPC=Cast<APDServiceNPC>(ServiceScreenNPC.Get())) ReturnId=NPC->GetDataHandle().RowName;
		Bookmark=Screen->CaptureMenuBookmark();Screen->DeactivateWidget();
	}
	auto* Journal=Cast<UPDJournalWidget>(PushWidgetToLayer(EPDUILayer::GameMenu,UPDJournalWidget::StaticClass()));
	if (!Journal) return false;Journal->SetReturnContext(ReturnId,Bookmark);Journal->OpenRecord(FocusRecord);return true;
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
bool UPDUISubsystem::HandleJournalShortcut(FKey Key)
{
	if (Key!=EKeys::Enter) return false;
	if (FSlateApplication::IsInitialized())
		if (const auto Focus=FSlateApplication::Get().GetUserFocusedWidget(GetLocalPlayer()->GetControllerId());Focus.IsValid() && Focus->GetTypeAsString().Contains(TEXT("EditableText"))) return false;
	for (const auto& Value:ViewModels) if (const auto* Model=Cast<UPDJournalViewModel>(Value.Get()))
	{
		const FName Id=Model->GetShortcutQuest();if (!Id.IsNone()) return OpenJournal(Id);
	}
	return false;
}
