#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "PDAnimNotify_UseSound.generated.h"

class UAnimMontage;

/**
 * 시간 행동(회복 주사) 사용 몽타주에서 시작 소리를 낼 순간을 표시한다. 주사는 바늘이 몸에 닿는 순간이다.
 *
 * 재생 중에 하는 일은 없다. 서버가 행동을 시작할 때 몽타주에서 이 시각을 읽어, 몽타주 길이에 대한 비율만큼
 * 사용 시간이 지난 뒤 시작 소리를 낸다. 사용 시간이 바뀌어 몽타주가 빨라지거나 느려져도 같은 순간에 맞는다.
 * 싱크를 고치려면 몽타주 에디터에서 이 노티파이를 옮긴다. 찍지 않으면 행동을 시작하자마자 소리를 낸다.
 */
UCLASS(meta = (DisplayName = "PD Use Sound"))
class PADO_API UPDAnimNotify_UseSound : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual FString GetNotifyName_Implementation() const override;

	/** 몽타주 길이에 대한 이 노티파이의 위치(0~1)다. 몽타주가 없거나 찍지 않았으면 0이다. */
	static float FindFraction(const UAnimMontage* Montage);
};
