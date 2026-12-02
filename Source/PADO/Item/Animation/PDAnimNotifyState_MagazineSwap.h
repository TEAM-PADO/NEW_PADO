#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "PDAnimNotifyState_MagazineSwap.generated.h"

/**
 * 재장전 몽타주에서 탄창을 빼는 순간부터 다시 꽂는 순간까지의 구간이다.
 * 손에 든 무기에 Magazine Visual Trait이 있으면 그동안 총의 탄창을 숨기고 손에 탄창을 들게 한다.
 * 몽타주를 재생하는 모든 머신에서 각자 보이기만 하며(복제·판정 없음), 몽타주가 끊겨도 끝에서 되돌린다.
 */
UCLASS(meta = (DisplayName = "Magazine Swap"))
class PADO_API UPDAnimNotifyState_MagazineSwap : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration,
		const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;
};
