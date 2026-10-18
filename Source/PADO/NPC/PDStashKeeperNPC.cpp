// Copyright PADO. All Rights Reserved.

#include "NPC/PDStashKeeperNPC.h"

#include "NPC/PDNPCPromptComponent.h"
#include "PADO/Inventory/Stash/PDStashAccessComponent.h"

APDStashKeeperNPC::APDStashKeeperNPC()
{
	StashAccess = CreateDefaultSubobject<UPDStashAccessComponent>(TEXT("StashAccess"));
	// 정거장에서는 인벤토리(Tab)를 열면 맵 어디서나 창고가 함께 열린다. 창고지기에게 다가가도 열 수 있다.
	StashAccess->SetOpenWithInventory(true);

	// 지금은 누르면 바로 창고가 열린다. 의뢰(Q00)가 붙으면 "대화"로 바꾼다.
	Prompt->NameKey = TEXT("NPC.StashKeeper.Name");
	Prompt->ActionKey = TEXT("Prompt.Stash");
}
