#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "PDAnimNotify_DrawComplete.generated.h"

/**
 * 꺼내기 몽타주에서 아이템을 쓸 수 있게 되는 시점을 표시한다.
 *
 * 이 노티파이를 찍은 시각이 곧 준비 시각이다. 서버가 아이템을 손에 들 때 몽타주에서
 * 이 시각을 읽어 준비 시각을 정하므로, 재생 중에 하는 일은 없다. 찍지 않으면 몽타주가
 * 끝나는 시각에 준비된다.
 */
UCLASS(meta = (DisplayName = "PD Draw Complete"))
class PADO_API UPDAnimNotify_DrawComplete : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual FString GetNotifyName_Implementation() const override;
};
