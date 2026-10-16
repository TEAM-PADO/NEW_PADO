// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "NPC/PDNPCBase.h"
#include "NPC/Enum/PDServiceNPCRole.h"
#include "PADO/Interaction/Interface/PDInteractable.h"
#include "PDServiceNPC.generated.h"

/**
 * 정거장 서비스 NPC(대장장이·보급상인·코어 전문가·가구 상인)다. 상호작용하면 서버가 이 플레이어의 NPC 이용을
 * 시작하고(`UPDInventoryCommandComponent::ServerOpenService`), 그 플레이어에게만 복제되어 NPC 창이 열린다.
 * 거리를 벗어나거나 출격 준비를 마치면 닫힌다. 여러 사람이 같은 NPC를 써도 각자 자기 창을 본다.
 */
UCLASS(Blueprintable)
class PADO_API APDServiceNPC : public APDNPCBase, public IPDInteractable
{
	GENERATED_BODY()

public:
	APDServiceNPC();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;

	EPDServiceNPCRole GetServiceRole() const { return ServiceRole; }
	void SetServiceRole(EPDServiceNPCRole InRole);

	/** 역할의 이름표 문구 키다(ST_NPC). */
	static const TCHAR* GetNameKey(EPDServiceNPCRole InRole);

	const FDataTableRowHandle& GetQuest() const { return Quest; }

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	EPDServiceNPCRole ServiceRole = EPDServiceNPCRole::Blacksmith;

	/** 의뢰 탭에 보이는 의뢰다(행 구조 FPDQuestDefinition). 의뢰 탭이 없는 역할은 비운다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|NPC", meta = (RowType = "/Script/PADO.PDQuestDefinition"))
	FDataTableRowHandle Quest;
};
