// 포함 기능
// - 좀비 몸의 시체 보관함 자리를 대신한다. 좀비는 아이템이 없어 시체를 열 수 없다(상호작용 대상 아님)
// - 공통 시체 컴포넌트(UPDCorpseLootComponent)를 상속만 하고, 사망 처리 흐름(시체 전환)은 그대로 둔다
#pragma once

#include "CoreMinimal.h"
#include "PADO/Inventory/Loot/PDCorpseLootComponent.h"
#include "PDZombieCorpseComponent.generated.h"

UCLASS(ClassGroup = (PD))
class PADO_API UPDZombieCorpseComponent : public UPDCorpseLootComponent
{
	GENERATED_BODY()

public:
	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override { return false; }
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override { return false; }
};
