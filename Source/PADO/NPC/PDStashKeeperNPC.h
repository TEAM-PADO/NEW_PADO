// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NPC/PDNPCBase.h"
#include "PDStashKeeperNPC.generated.h"

class UPDStashAccessComponent;

/**
 * 정거장의 창고지기다. 상호작용하면 상호작용한 플레이어 본인의 개인 창고가 인벤토리 화면 옆에 열린다.
 * 창고를 여는 판정·거리·명령은 창고 컴포넌트(`UPDStashAccessComponent`)가 서버에서 처리하고, 결과는
 * 그 플레이어에게만 복제되어 화면이 열린다. 여러 사람이 같은 창고지기를 써도 각자 자기 창고를 본다.
 * 출격 준비를 마친 뒤에도 쓸 수 있다. 정거장에서는 인벤토리(Tab)를 열 때도 창고가 함께 열린다.
 */
UCLASS(Blueprintable)
class PADO_API APDStashKeeperNPC : public APDNPCBase
{
	GENERATED_BODY()

public:
	APDStashKeeperNPC();

	UPDStashAccessComponent* GetStashAccess() const { return StashAccess; }

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	TObjectPtr<UPDStashAccessComponent> StashAccess;
};
