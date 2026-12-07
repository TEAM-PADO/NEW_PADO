#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "PDAnimNotifyState_TossHeldItem.generated.h"

/**
 * 다 쓴 소모품을 던져 버리는 구간이다(회복 주사 사용 몽타주). 시작 순간에 손에 든 아이템의 모습을
 * 숨기고, 같은 모습의 물리 사본을 손 위치에서 옆으로 던진다. 사본은 잠시 뒤 사라진다.
 * 몽타주를 재생하는 모든 머신에서 각자 보이기만 하며(복제·판정 없음), 끝에서 손의 아이템을 다시 보인다.
 * 아이템이 남아 있으면 다음 것을 든 모습으로 돌아오고, 마지막 것이면 소모로 손이 이미 비어 있다.
 */
UCLASS(meta = (DisplayName = "Toss Held Item"))
class PADO_API UPDAnimNotifyState_TossHeldItem : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration,
		const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	/** 캐릭터 기준 던지는 속도다. X 앞, Y 오른쪽, Z 위(cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Toss")
	FVector LocalVelocity = FVector(60.0f, 320.0f, 180.0f);

	/** 던질 때 더하는 회전 속도(도/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Toss", meta = (ClampMin = "0.0"))
	float SpinDegreesPerSecond = 720.0f;

	/** 던진 사본이 사라지기까지의 시간이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Toss", meta = (ClampMin = "0.5", Units = "s"))
	float LifeSpan = 6.0f;
};
