// Copyright PADO. All Rights Reserved.

#include "NPC/PDMultiplayerNPC.h"

#include "NPC/PDNPCPromptComponent.h"

APDMultiplayerNPC::APDMultiplayerNPC()
{
	Prompt->NameKey = TEXT("NPC.Departure.Name");
}

bool APDMultiplayerNPC::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	// 개인 거점은 폐지됐습니다. 기존 에셋 참조만 유지하고 방 메뉴 진입점은 닫습니다.
	return false;
}

bool APDMultiplayerNPC::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	return false;
}
