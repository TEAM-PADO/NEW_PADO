#include "UI/PDUISettings.h"

#include "Engine/DataTable.h"

namespace PDUISettingsPaths
{
	const TCHAR* DefaultNPCDataTable = TEXT("/Game/PADO/NPC/DT_NPCs.DT_NPCs");
	const TCHAR* DefaultNPCQuestTable = TEXT("/Game/PADO/NPC/DT_ServiceNPCQuests.DT_ServiceNPCQuests");

	const UDataTable* LoadTable(const TSoftObjectPtr<UDataTable>& Configured, const TCHAR* DefaultPath)
	{
		if (const UDataTable* Table = Configured.LoadSynchronous())
		{
			return Table;
		}
		return LoadObject<UDataTable>(nullptr, DefaultPath);
	}
}

FName UPDUISettings::GetCategoryName() const
{
	return TEXT("Game");
}

const UDataTable* UPDUISettings::LoadNPCDataTable() const
{
	return PDUISettingsPaths::LoadTable(NPCDataTable, PDUISettingsPaths::DefaultNPCDataTable);
}

const UDataTable* UPDUISettings::LoadNPCQuestTable() const
{
	return PDUISettingsPaths::LoadTable(NPCQuestTable, PDUISettingsPaths::DefaultNPCQuestTable);
}
