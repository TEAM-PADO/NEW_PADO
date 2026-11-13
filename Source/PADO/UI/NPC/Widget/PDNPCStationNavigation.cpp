#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/PDUISubsystem.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"

void UPDNPCTradeWidget::BindStationNavigation()
{
	if(auto* Button=Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this,TEXT("StationJournalButton"))))
	{
		Button->OnClicked().RemoveAll(this);
		Button->OnClicked().AddWeakLambda(this,[this]{if(!IsBusy())if(auto* Player=GetOwningLocalPlayer())if(auto* UI=Player->GetSubsystem<UPDUISubsystem>())UI->OpenJournal();});
	}
	const TPair<const TCHAR*, FName> Shortcuts[] = {
		{TEXT("StationSupplierShortcut"), TEXT("NPC_Supplier")},
		{TEXT("StationBlacksmithShortcut"), TEXT("NPC_Blacksmith")},
		{TEXT("StationResearchShortcut"), TEXT("NPC_CoreSpecialist")}};
	for (const auto& Shortcut : Shortcuts)
		if (auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, Shortcut.Key)))
		{
			Button->OnClicked().RemoveAll(this);
			Button->OnClicked().AddWeakLambda(this, [this, Id = Shortcut.Value] { SwitchStationNPC(Id); });
		}
}

void UPDNPCTradeWidget::SwitchStationNPC(const FName NpcId)
{
	const auto* Player = GetOwningLocalPlayer();
	const auto* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	auto* Owner = GetOwningPlayer();
	auto* Commands = Owner ? Owner->FindComponentByClass<UPDInventoryCommandComponent>() : nullptr;
	if (!UI || !UI->IsInStation() || !Commands || IsBusy()) return;
	// The normal server service request owns closing the old endpoint and opening
	// the new screen. Navigation never bypasses readiness or transaction checks.
	Commands->RequestOpenStationService(NpcId);
}
