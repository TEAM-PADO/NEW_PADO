// 포함 기능
// - 드론 ABP가 읽는 값을 프레임마다 한 번 계산한다(모든 머신, 복제 값만 사용). 같은 메시를 쓰는 센트리 임시 외형도 쓴다
// - 몸 기준 이동 방향(방향별 기울기 블렌드스페이스 입력), 속도 비율, 호버 흔들림, 무기 전개 가중치, 총 팔 조준 회전
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "PDDroneAnimInstance.generated.h"

UCLASS()
class PADO_API UPDDroneAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	/** 몸 기준 이동 방향과 속도 비율(-1~1). 블렌드스페이스의 RL·FB 축이다. 축 범위가 다르면 MovementAxisScale을 곱한다. */
	UPROPERTY(BlueprintReadOnly, Category="PADO|AI|Drone|Animation")
	float MoveRight = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category="PADO|AI|Drone|Animation")
	float MoveForward = 0.0f;
	/** 현재 속도 / 최대 비행 속도(0~1). 프로펠러 재생 속도 등에 쓴다. */
	UPROPERTY(BlueprintReadOnly, Category="PADO|AI|Drone|Animation")
	float SpeedRatio = 0.0f;
	/** 사인파 호버 흔들림. 루트 본에 더하는 위치(cm)와 회전(도)이다. */
	UPROPERTY(BlueprintReadOnly, Category="PADO|AI|Drone|Animation")
	FVector HoverOffset = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="PADO|AI|Drone|Animation")
	FRotator HoverRotation = FRotator::ZeroRotator;
	/** 교전 중 총 팔을 펼쳤다. */
	UPROPERTY(BlueprintReadOnly, Category="PADO|AI|Drone|Animation")
	bool bWeaponDeployed = false;
	/** 총 팔 전개 포즈의 가중치(0 접힘 ~ 1 펼침). 전개 상태를 DeployInterpSpeed로 따라간다. */
	UPROPERTY(BlueprintReadOnly, Category="PADO|AI|Drone|Animation")
	float DeployAlpha = 0.0f;
	/** 몸 기준 조준 각도(도). 팔 뿌리(arm_00)는 Yaw, 총(arm_03)은 Pitch만 돌린다. 펼치지 않았으면 0으로 돌아간다. */
	UPROPERTY(BlueprintReadOnly, Category="PADO|AI|Drone|Animation")
	FRotator GunYawRotation = FRotator::ZeroRotator;
	UPROPERTY(BlueprintReadOnly, Category="PADO|AI|Drone|Animation")
	FRotator GunPitchRotation = FRotator::ZeroRotator;

	/** 블렌드스페이스 축 범위가 -1~1이 아니면 그 최대값을 넣는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Animation")
	float MovementAxisScale = 1.0f;
	/** 방향 입력이 바뀔 때 따라가는 속도. 클수록 빠르다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Animation", meta=(ClampMin="0.0"))
	float MovementInterpSpeed = 4.0f;
	/** 전개 가중치가 따라가는 속도(초당 변화량). 2면 0.5초에 다 펼친다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Animation", meta=(ClampMin="0.0"))
	float DeployInterpSpeed = 2.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Animation", meta=(ClampMin="0.0", Units="cm"))
	float HoverAmplitude = 4.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Animation", meta=(ClampMin="0.0", Units="deg"))
	float HoverRotationAmplitude = 2.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Animation", meta=(ClampMin="0.0", Units="Hz"))
	float HoverFrequency = 0.6f;
	/** 총 팔이 돌 수 있는 범위. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Animation", meta=(ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float MaxAimPitchUp = 30.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Animation", meta=(ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float MaxAimPitchDown = 60.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Animation", meta=(ClampMin="0.0", ClampMax="180.0", Units="deg"))
	float MaxAimYaw = 45.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Animation", meta=(ClampMin="0.0"))
	float AimInterpSpeed = 8.0f;

	/** 몸 회전 BodyRotation 기준 조준 각도. 범위 밖은 자른다. 계산만 한다. */
	static FRotator ComputeLocalAim(const FRotator& AimWorld, const FRotator& BodyRotation,
		float PitchUp, float PitchDown, float Yaw);

private:
	FRotator AimRotation = FRotator::ZeroRotator;
	/** 기기마다 흔들림 위상이 달라 여러 대가 같이 흔들리지 않는다. */
	float HoverPhase = -1.0f;
	float HoverTime = 0.0f;
};
