#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "PDGE_Heal.generated.h"

class UAbilitySystemComponent;

/**
 * 공용 회복 GE다. 즉시 적용되고, 회복량을 SetByCaller `Data.Heal`로 받는다.
 *
 * 체력에 바로 더한다. 최대 체력을 넘지 않게 자르는 것은 UPDHealthAttributeSet이 한다.
 * 빈사·사망한 대상을 거르는 것은 회복을 요청한 쪽(Restore Health Fragment)이 한다.
 */
UCLASS(meta = (DisplayName = "PDGE_Heal"))
class PADO_API UPDGE_Heal : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UPDGE_Heal();

	/**
	 * 서버에서 Source ASC가 Target ASC의 체력을 회복한다. Instigator는 Source ASC의 소유자,
	 * EffectCauser는 회복을 일으킨 물체다. 반환값은 Effect를 실행했는지다.
	 */
	static bool ApplyHeal(
		UAbilitySystemComponent& Source,
		UAbilitySystemComponent& Target,
		float Amount,
		AActor* EffectCauser);
};
