// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "NPC/PDNPCBase.h"
#include "NPC/Struct/PDNPCData.h"
#include "PADO/Interaction/Interface/PDInteractable.h"
#include "PDServiceNPC.generated.h"

/**
 * 캠프 서비스 NPC(대장장이·보급상인·코어 전문가)의 공용 액터다. 누구인지는 NPC 데이터 행(`DT_NPCs`, `FPDNPCData`)이 정한다.
 * 이름표는 "{이름} · {역할}", NPC 창의 탭은 데이터의 서비스와 의뢰로 정해진다.
 * 상호작용하면 서버가 이 플레이어의 NPC 이용을 시작하고(`UPDInventoryCommandComponent::ServerOpenService`), 그 플레이어에게만
 * 복제되어 NPC 창이 열린다. 거리를 벗어나거나 출격 준비를 마치면 닫힌다. 여러 사람이 같은 NPC를 써도 각자 자기 창을 본다.
 */
UCLASS(Blueprintable)
class PADO_API APDServiceNPC : public APDNPCBase, public IPDInteractable
{
	GENERATED_BODY()

public:
	APDServiceNPC();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostInitializeComponents() override;
	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;

	/** 이 NPC의 데이터 행이다. 행을 고르지 않았거나 없으면 null이다. */
	const FPDNPCData* GetData() const;
	const FDataTableRowHandle& GetDataHandle() const { return Data; }

	/** NPC 데이터 행을 고른다. 이름표도 그 행을 따른다. */
	void SetData(const UDataTable* Table, FName RowName);

	/** 역할이다. 데이터가 없으면 대장장이다. */
	EPDServiceNPCRole GetServiceRole() const;

	/** 역할 이름 문구 키다(ST_NPC, 예: "대장장이"). */
	static const TCHAR* GetRoleNameKey(EPDServiceNPCRole InRole);

	/** 이름표 문구다: "{이름} · {역할}". 이름이 비면 역할 이름만이다. */
	static FText MakeNameTag(const FPDNPCData& InData);

	/** 이름표 문구다. 데이터가 없으면 역할 이름이다. NPC 창 제목에도 쓴다. */
	FText GetNameTag() const;

	/** NPC별 대화 카메라 구도. 레벨의 NPC 인스턴스 또는 블루프린트에서 위치와 회전을 조정한다. */
	const USceneComponent* GetConversationCameraAnchor() const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|NPC|Camera")
	TObjectPtr<class UArrowComponent> ConversationCameraAnchor;
	/** 이 NPC가 누구인지 정하는 데이터 행이다(`DT_NPCs`). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|NPC", meta = (RowType = "/Script/PADO.PDNPCData"))
	FDataTableRowHandle Data;

private:
	void RefreshNameTag();
};
