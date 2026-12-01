#include "UI/PDUISubsystem.h"
#include "UI/Journal/PDJournalViewModel.h"
#include "UI/Journal/PDQuestFeedbackWidget.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "NPC/PDServiceNPC.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/LocalPlayer.h"
#include "InputCoreTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"

bool UPDUISubsystem::OpenJournal(FName FocusRecord)
{
	if (!IsInStation() || (ServiceScreen.IsValid() && ServiceScreen->IsActivated())) return false;
	// A quest notification opens the selected record on its issuing NPC's quest page.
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
bool UPDUISubsystem::DismissQuestNotice()
{
	auto* Notice=PrimaryLayout ? Cast<UPDQuestFeedbackWidget>(PrimaryLayout->GetWidgetFromName(TEXT("QuestFeedback"))) : nullptr;
	return Notice && Notice->DismissQuestNotice();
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
