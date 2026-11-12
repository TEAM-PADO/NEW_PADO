#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "PDFirstPersonAimAnimInstance.generated.h"

class UAnimSequenceBase;

/**
 * 1인칭 조준 리그의 애니메이션이다. Animation Blueprint 없이 코드에서 세 동작을 섞는다.
 *
 * - 대기와 이동 반복 동작을 사수의 수평 속도 비율로 섞는다.
 * - 사격 동작은 한 발마다 처음부터 다시 재생하고 끝나면 반복 동작으로 돌아간다.
 *
 * 조준은 대기·이동·사격만 있는 상태다. 재장전은 조준을 풀므로 여기서 다루지 않는다.
 * 동작은 First Person Aim Component가 아이템의 First Person Aim Trait에서 넣어 준다.
 */
UCLASS(Transient, NotBlueprintable)
class PADO_API UPDFirstPersonAimAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** 재생할 동작을 정한다. Idle이 없으면 기본 자세다. 바꾸면 처음부터 재생한다. */
	void SetAnimations(UAnimSequenceBase* InIdle, UAnimSequenceBase* InMove, UAnimSequenceBase* InFire);

	/** 사격 동작을 처음부터 재생한다. 사격 동작이 없으면 아무것도 하지 않는다. */
	void PlayFire();

	/** 이동 동작을 섞은 비율이다(0~1). */
	float GetMoveWeight() const { return MoveWeight; }

	/** 사격 동작을 섞은 비율이다(0~1). */
	float GetFireWeight() const { return FireWeight; }

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

private:
	friend struct FPDFirstPersonAimAnimInstanceProxy;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> IdleAnimation;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> MoveAnimation;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> FireAnimation;

	float IdleTime = 0.0f;
	float MoveTime = 0.0f;
	float FireTime = 0.0f;
	float MoveWeight = 0.0f;
	float FireWeight = 0.0f;
	bool bFirePlaying = false;

	/** 계산한 재생 상태를 평가 스레드가 읽는 프록시로 옮긴다. */
	void PushToProxy();
};
