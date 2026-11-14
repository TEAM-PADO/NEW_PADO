#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/PDUISubsystem.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"

void UPDNPCTradeWidget::BindStationNavigation()
{
	for (const auto& Name:{FName(TEXT("StationBackAction")),FName(TEXT("StationInventoryAction")),FName(TEXT("StationPartyAction")),FName(TEXT("StationSettingsAction"))})
		if(auto* Button=Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this,Name)))
		{
			Button->OnClicked().RemoveAll(this);
			Button->OnClicked().AddWeakLambda(this,[this,Name]
			{
				auto* Player=GetOwningLocalPlayer();auto* UI=Player?Player->GetSubsystem<UPDUISubsystem>():nullptr;
				if(Name==TEXT("StationBackAction")){CloseScreen();return;}
				if(!UI)return;
				if(Name==TEXT("StationInventoryAction"))UI->OpenInventoryFromStationService(*this);
				else if(Name==TEXT("StationPartyAction"))UI->OpenStationParty();
				else UI->OpenStationSettings();
			});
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
