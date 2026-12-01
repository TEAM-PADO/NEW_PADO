#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/NPC/Widget/PDNPCShortcutButton.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/PDUISubsystem.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "NPC/PDServiceNPC.h"
#include "GameFramework/PlayerController.h"
#include "Engine/DataTable.h"
#include "Engine/LocalPlayer.h"

namespace
{
	const TPair<FName, FName> StationShortcuts[] = {
		{TEXT("StationSupplierShortcut"), TEXT("NPC_Supplier")},
		{TEXT("StationBlacksmithShortcut"), TEXT("NPC_Blacksmith")},
		{TEXT("StationResearchShortcut"), TEXT("NPC_CoreSpecialist")}};
}

void UPDNPCTradeWidget::BindStationNavigation()
{
	for (const auto& Name:{FName(TEXT("StationBackAction")),FName(TEXT("StationInventoryAction")),FName(TEXT("StationPartyAction"))})
		if(auto* Button=Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this,Name)))
		{
			Button->OnClicked().RemoveAll(this);
			Button->OnClicked().AddWeakLambda(this,[this,Name]
			{
				auto* Player=GetOwningLocalPlayer();auto* UI=Player?Player->GetSubsystem<UPDUISubsystem>():nullptr;
				if(Name==TEXT("StationBackAction")){CloseScreen();return;}
				if(!UI)return;
				if(Name==TEXT("StationInventoryAction"))UI->OpenInventoryFromStationService(*this);
				else UI->OpenStationParty();
			});
		}
	for (const auto& Shortcut : StationShortcuts)
		if (auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, Shortcut.Key)))
		{
			Button->OnClicked().RemoveAll(this);
			Button->OnClicked().AddWeakLambda(this, [this, Id = Shortcut.Value] { SwitchStationNPC(Id); });
		}
}

void UPDNPCTradeWidget::RefreshStationShortcuts(const APDServiceNPC* NPC, const UPDServiceComponent* Service)
{
	const UDataTable* const Table = NPC ? NPC->GetDataHandle().DataTable.Get() : nullptr;
	for (const auto& Shortcut : StationShortcuts)
	{
		auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, Shortcut.Key));
		if (!Button) continue;
		const bool bSelected = NPC && NPC->GetDataHandle().RowName == Shortcut.Value;
		if (auto* Portrait = Cast<UPDNPCShortcutButton>(Button)) Portrait->SetNPCSelected(bSelected);
		else Button->SetIsSelected(bSelected, false);
		const auto* Data = Table && Service ? Table->FindRow<FPDNPCData>(Shortcut.Value, TEXT("Station NPC shortcut"), false) : nullptr;
		Button->SetQuestNotification(Data ? PDServiceNPCUI::GetQuestMarker(Data, *Service) : EPDQuestMarker::None);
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
