// Copyright PADO. All Rights Reserved.

#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "NPC/Service/PDQuestEvaluation.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"

#include "Engine/Texture2D.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/PDUILog.h"
#include "UI/PDUISettings.h"

namespace PDServiceNPCUI
{
	TArray<EPDServiceTab> GetTabs(const FPDNPCData& Data)
	{
		TArray<EPDServiceTab> Tabs;
		for (const EPDNPCService Service : Data.Services)
		{
			switch (Service)
			{
			case EPDNPCService::Buy:
			case EPDNPCService::Sell:
				Tabs.AddUnique(EPDServiceTab::Trade);
				break;
			case EPDNPCService::Craft:
				Tabs.AddUnique(EPDServiceTab::Craft);
				break;
			case EPDNPCService::CoreCraft:
				Tabs.AddUnique(EPDServiceTab::CoreCraft);
				break;
			case EPDNPCService::Research:
				Tabs.AddUnique(EPDServiceTab::Upgrade);
				break;
			}
		}
		if (!Data.Quests.IsEmpty())
		{
			Tabs.AddUnique(EPDServiceTab::Quest);
		}
		return Tabs;
	}

	TArray<EPDServiceTab> GetTabs(const APDServiceNPC& NPC)
	{
		if (const FPDNPCData* Data = NPC.GetData())
		{
			TArray<EPDServiceTab> Tabs = GetTabs(*Data);
			if (!Tabs.IsEmpty())
			{
				return Tabs;
			}
		}
		UE_LOG(LogPDUI, Warning, TEXT("Service NPC %s has no NPC data row or services. Showing the trade tab only."), *GetNameSafe(&NPC));
		return {EPDServiceTab::Trade};
	}

	TArray<const TCHAR*> GetTabLineKeys(const EPDServiceNPCRole Role, const EPDServiceTab Tab)
	{
		switch (Role)
		{
		case EPDServiceNPCRole::Blacksmith:
			return Tab == EPDServiceTab::Craft ? TArray<const TCHAR*>{TEXT("Service.Blacksmith.Craft1"), TEXT("Service.Blacksmith.Craft2")} : TArray<const TCHAR*>();
		case EPDServiceNPCRole::CoreSpecialist:
			if (Tab == EPDServiceTab::CoreCraft) return {TEXT("Service.Core.Craft1")};
			if (Tab == EPDServiceTab::Upgrade) return {TEXT("Service.Core.Upgrade1"), TEXT("Service.Core.Upgrade2")};
			return {};
		case EPDServiceNPCRole::Supplier:
		default:
			return Tab == EPDServiceTab::Trade ? TArray<const TCHAR*>{TEXT("Service.Supplier.Trade1"), TEXT("Service.Supplier.Trade2")} : TArray<const TCHAR*>();
		}
	}

	void ConfigureScreen(UPDNPCTradeWidget& Screen, const APDServiceNPC& NPC)
	{
		const EPDServiceNPCRole Role = NPC.GetServiceRole();
		Screen.SetServiceTitle(NPC.GetNameTag());
		const TArray<EPDServiceTab> Tabs = GetTabs(NPC);
		for (const EPDServiceTab Tab : Tabs)
		{
			TArray<FText> Lines;
			for (const TCHAR* Key : GetTabLineKeys(Role, Tab))
			{
				Lines.Add(UPDInteractionPromptWidget::Text(Key));
			}
			Screen.SetTabLines(Tab, MoveTemp(Lines));
		}
		Screen.SetServiceTabs(Tabs);
		// NPC를 열면 대화 화면부터 보인다.
		Screen.SetGreeting(GetGreeting(NPC));
		Screen.ShowDialog();
		Screen.BindNPCService(NPC);
		if (NPC.ActorHasTag(TEXT("PD.Station.MenuService")) && !Tabs.IsEmpty()) Screen.ShowServiceTab(Tabs[0]);
	}

	FText GetGreeting(const APDServiceNPC& NPC)
	{
		// 인사는 NPC 행마다 ST_NPC의 Greeting.<행 이름>이고, 없으면 공통 인사다. 대사는 PM이 정할 때까지 임시 문구다.
		const FPDNPCData* Data = NPC.GetData();
		const FText Fallback = UPDInteractionPromptWidget::Text(TEXT("Greeting.Default"));
		if (!Data)
		{
			return Fallback;
		}
		const FString Key = TEXT("Greeting.") + NPC.GetDataHandle().RowName.ToString();
		FString Source;
		const FStringTableConstPtr Table = FStringTableRegistry::Get().FindStringTable(UPDInteractionPromptWidget::GetTableId());
		return Table.IsValid() && Table->GetSourceString(Key, Source) ? UPDInteractionPromptWidget::Text(*Key) : Fallback;
	}

	EPDQuestMarker GetQuestMarker(const FPDNPCData* Data, const UPDServiceComponent& Service)
	{
		const UDataTable* Quests = Service.GetServiceQuests();
		if (!Data || !Quests) return EPDQuestMarker::None;
		const FPDServiceRuntimeState& State = Service.GetRuntimeState();
		EPDQuestMarker Marker = EPDQuestMarker::None;
		for (const FName Id : Data->Quests)
		{
			const FPDServiceQuestData* Quest = Quests->FindRow<FPDServiceQuestData>(Id, TEXT("Quest marker"), false);
			if (!Quest || (Quest->bAutoAccept && Quest->Objectives.IsEmpty()) || State.CompletedQuests.Contains(Id)) continue;
			if (State.AcceptedQuests.Contains(Id))
			{
				if (Service.EvaluateQuest(Id).bReadyToSubmit) return EPDQuestMarker::Ready;
			}
			else if (Service.HasQuestPrerequisite(*Quest))
			{
				Marker = EPDQuestMarker::Available;
			}
		}
		return Marker;
	}

}
