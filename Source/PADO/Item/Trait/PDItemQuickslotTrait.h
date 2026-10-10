#pragma once

#include "CoreMinimal.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PDItemQuickslotTrait.generated.h"

/**
 * 퀵슬롯(3~6번)에 등록할 수 있는 아이템에 추가한다.
 *
 * 퀵슬롯은 이 종류를 가리키기만 하고 아이템은 인벤토리에 그대로 둔다. 번호 키로 고르면 손에는
 * 보여 주기용 액터를 든다. 무기는 장착칸으로 들므로 이 Trait을 넣지 않는다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "Quickslot"))
class PADO_API UPDItemQuickslotTrait : public UPDItemTrait
{
	GENERATED_BODY()
};
