#pragma once

#include "CoreMinimal.h"
#include "PADO/Item/Trait/PDItemTrait.h"
#include "PDItemDrawTrait.generated.h"

class UAnimMontage;

/**
 * 손에 들 때 재생하는 꺼내기 몽타주다.
 *
 * 손에 들어온 순간부터 준비 시각까지는 이 아이템을 쏘거나 쓰거나 재장전하지 못한다.
 * 아이템 전환·줍기는 막지 않는다. 준비 시각은 몽타주의 Draw Complete 노티파이가 정하고,
 * 노티파이가 없으면 몽타주 끝이다. Trait이 없거나 몽타주를 비우면 바로 쓸 수 있다.
 * 꺼내기 상태와 재생은 손(`UPDHeldItemComponent`)이 맡는다. 소리는 몽타주 노티파이로 넣는다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "Draw"))
class PADO_API UPDItemDrawTrait : public UPDItemTrait
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings")
	TObjectPtr<UAnimMontage> DrawMontage;

	/** 손에 든 뒤 쓸 수 있게 되는 시각이다. 노티파이가 없으면 몽타주 길이, 몽타주가 없으면 0이다. */
	float GetReadyTime() const;
};
