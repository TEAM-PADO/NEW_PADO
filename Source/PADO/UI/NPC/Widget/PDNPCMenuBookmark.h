#pragma once

#include "CoreMinimal.h"
#include "NPC/Service/Enum/PDShopTab.h"
#include "UI/NPC/Enum/PDServiceTab.h"
#include "UI/NPC/Enum/PDTradeMode.h"
#include "UI/NPC/Struct/PDTradeLine.h"

/** Client-only location in a vendor screen. Restored against a fresh server snapshot. */
struct FPDNPCMenuBookmark
{
	EPDServiceTab ServiceTab = EPDServiceTab::Trade;
	EPDShopTab ShopTab = EPDShopTab::Other;
	EPDTradeMode Mode = EPDTradeMode::Buy;
	// Trade offer row, quest row, or recipe item tag name on Craft/CoreCraft pages.
	// Upgrade stores a research row; Quantity is its inspected stage (0 follows next).
	FName OfferId;
	int32 Quantity = 1;
	float ScrollOffset = 0.f;
	TArray<FPDTradeLine> SellLines;
};
