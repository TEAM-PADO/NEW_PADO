// Copyright PADO. All Rights Reserved.

#include "NPC/PDServiceNPC.h"

#include "Character/PDCharacterBase.h"
#include "NPC/PDNPCPromptComponent.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"

APDServiceNPC::APDServiceNPC()
{
	Prompt->NameKey = GetNameKey(ServiceRole);
}

void APDServiceNPC::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	// 맵에 놓은 뒤 역할을 바꿔도 이름표가 따라간다.
	Prompt->NameKey = GetNameKey(ServiceRole);
}

void APDServiceNPC::SetServiceRole(const EPDServiceNPCRole InRole)
{
	ServiceRole = InRole;
	Prompt->NameKey = GetNameKey(ServiceRole);
}

const TCHAR* APDServiceNPC::GetNameKey(const EPDServiceNPCRole InRole)
{
	switch (InRole)
	{
	case EPDServiceNPCRole::Supplier: return TEXT("NPC.Supplier.Name");
	case EPDServiceNPCRole::CoreSpecialist: return TEXT("NPC.CoreSpecialist.Name");
	case EPDServiceNPCRole::FurnitureMerchant: return TEXT("NPC.FurnitureMerchant.Name");
	case EPDServiceNPCRole::Blacksmith:
	default: return TEXT("NPC.Blacksmith.Name");
	}
}

bool APDServiceNPC::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	return Context.Instigator && Context.Instigator->IsAlive() &&
		UPDInventoryCommandComponent::FindForPawn(Context.Instigator) != nullptr;
}

bool APDServiceNPC::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	// 서버에서만 불린다. 출격 준비·거리 검사는 명령 컴포넌트가 한다.
	UPDInventoryCommandComponent* Commands = Context.Instigator ? UPDInventoryCommandComponent::FindForPawn(Context.Instigator) : nullptr;
	return HasAuthority() && Commands && Commands->ServerOpenService(this);
}
