// Copyright PADO. All Rights Reserved.
#include "UI/PDUISubsystem.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/PDUISettings.h"
#include "UI/Station/PDStationPartyWidget.h"
#include "UI/Station/PDStationOutfitWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"

bool UPDUISubsystem::OpenStationParty()
{
	if (!IsInStation() || !PrimaryLayout) return false;
	for (auto Layer:{EPDUILayer::Modal,EPDUILayer::GameMenu})
		if (const auto* Stack=PrimaryLayout->GetLayerStack(Layer);Stack && Stack->GetActiveWidget()) return false;
	const auto Class=LoadClass<UPDStationPartyWidget>(nullptr,TEXT("/Game/PADO/UI/Station/WBP_StationParty.WBP_StationParty_C"));
	return Class && PushWidgetToLayer(EPDUILayer::Modal,Class)!=nullptr;
}
bool UPDUISubsystem::OpenStationSettings()
{
	if (!IsInStation() || !PrimaryLayout) return false;
	for (auto Layer:{EPDUILayer::Modal,EPDUILayer::GameMenu})
		if (const auto* Stack=PrimaryLayout->GetLayerStack(Layer);Stack && Stack->GetActiveWidget()) return false;
	const auto Class=GetDefault<UPDUISettings>()->GameMenuClass.LoadSynchronous();
	return Class && PushWidgetToLayer(EPDUILayer::Modal,Class)!=nullptr;
}

bool UPDUISubsystem::OpenStationOutfit(TSubclassOf<UPDStationOutfitWidget> Class)
{
	if (!Class || !IsInStation() || !PrimaryLayout) return false;
	for (const auto Layer : {EPDUILayer::Modal, EPDUILayer::GameMenu})
		if (const auto* Stack = PrimaryLayout->GetLayerStack(Layer); Stack && Stack->GetActiveWidget()) return false;
	return PushWidgetToLayer(EPDUILayer::Modal, Class) != nullptr;
}
