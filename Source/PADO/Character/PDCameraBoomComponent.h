#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SpringArmComponent.h"
#include "PDCameraBoomComponent.generated.h"

/**
 * 카메라 한 방향(높이·어깨·뒤)의 허용 거리다. 줄어들 때는 부드럽게 따라가되 실제 벽 거리를 절대 넘지 않고,
 * 다시 늘어날 때는 잠시 그대로 있다가 천천히 늘어난다. 늘어나는 동안에는 벽보다 앞에 있으므로 벽이 뚫려 보이지 않는다.
 */
struct FPDCameraBoomLimit
{
	/**
	 * 한 프레임 진행하고 이번에 쓸 거리를 돌려준다.
	 * Desired는 막히지 않았을 때의 거리, Target은 예측까지 반영해 가려는 거리, Hard는 지금 실제로 비어 있는 거리다.
	 */
	float Update(float Desired, float Target, float Hard, float DeltaTime, float PullInSpeed, float ReturnSpeed, float ReturnDelay);

	/** 지금 거리를 바로 줄인다. 늘리지는 않는다. */
	void PullTo(float NewValue, float ReturnDelay);

	float Value = 0.f;

private:
	float HoldTime = 0.f;
	bool bLimited = false;
	bool bInitialized = false;
};

/**
 * 실내에서 카메라가 벽에 부딪혀 앞뒤로 왕복하는 것을 줄이는 카메라 암이다.
 *
 * 엔진 카메라 암은 몸 중심에서 카메라까지 대각선으로 한 번만 검사해서 옆벽에도 카메라가 앞으로 당겨지고,
 * 막힘이 풀리면 바로 원래 자리로 돌아간다. 이 암은 다음과 같이 바꾼다.
 * 1. 위, 옆, 뒤로 나누어 검사한다. 옆벽은 어깨 간격만, 뒷벽은 뒤 거리만 줄인다.
 *    어깨를 조금 좁히면 뒤가 트이는 곳(문, 기둥 옆)에서는 뒤 거리 대신 어깨 간격을 줄인다.
 * 2. 되돌아갈 때만 ReturnDelay만큼 기다렸다가 천천히 늘어난다.
 * 3. 이동과 회전 방향으로 PredictionTime 뒤의 자리를 미리 검사해 벽에 닿기 전에 부드럽게 당긴다.
 *
 * 이 머신의 플레이어가 보고 있는 몸에만 적용한다. 나머지 몸(서버의 원격 플레이어 포함)은 엔진 방식 그대로다.
 * 회전·위치 지연과 막히지 않은 위치는 엔진 계산을 그대로 쓴다. 화면 표현만 다루며 복제하지 않는다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDCameraBoomComponent : public USpringArmComponent
{
	GENERATED_BODY()

protected:
	virtual void UpdateDesiredArmLocation(bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime) override;

	/** 예측한 벽 때문에 미리 당기는 속도다(1/초). 실제로 막히면 속도와 관계없이 벽 앞까지 바로 당긴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CameraCollision", meta = (ClampMin = "0.1", DisplayName = "미리 당기는 속도 (PullInSpeed)"))
	float PullInSpeed = 12.f;

	/** 막힘이 풀린 뒤 원래 거리로 돌아가는 속도다(1/초). 작을수록 천천히 돌아간다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CameraCollision", meta = (ClampMin = "0.1", DisplayName = "복귀 속도 (ReturnSpeed)"))
	float ReturnSpeed = 3.f;

	/** 막힘이 풀려도 이 시간 동안 그대로 있다가 돌아간다. 그 안에 다시 막히면 움직이지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CameraCollision", meta = (ClampMin = "0.0", Units = "s", DisplayName = "복귀 대기 시간 (ReturnDelay)"))
	float ReturnDelay = 0.3f;

	/** 지금 속도로 이만큼 움직이고 회전한 뒤의 카메라 자리를 미리 검사한다. 0이면 예측하지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CameraCollision", meta = (ClampMin = "0.0", ClampMax = "1.0", Units = "s", DisplayName = "예측 시간 (PredictionTime)"))
	float PredictionTime = 0.2f;

	/** 회전 예측의 최대 각도다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CameraCollision", meta = (ClampMin = "0.0", ClampMax = "90.0", Units = "deg", DisplayName = "회전 예측 최대 각도 (MaxPredictionYaw)"))
	float MaxPredictionYaw = 45.f;

	/** 뒤 거리를 지키려고 어깨 간격을 줄일 때 남기는 최소 간격이다. 너무 작으면 내 몸이 조준점을 가린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CameraCollision", meta = (ClampMin = "0.0", Units = "cm", DisplayName = "최소 어깨 간격 (MinSideOffset)"))
	float MinSideOffset = 20.f;

private:
	/** 한 자리에서 잰 빈 공간이다. */
	struct FRoom
	{
		/** 옆으로 실제 비어 있는 거리. */
		float ClearSide = 0.f;
		/** 고른 어깨 간격과 그 간격에서 뒤로 비어 있는 거리. */
		float Side = 0.f;
		float Length = 0.f;
	};

	/** 카메라가 놓일 방향과 막히지 않았을 때의 거리다. */
	struct FPose
	{
		FVector Right = FVector::RightVector;
		FVector Back = FVector::BackwardVector;
		float Side = 0.f;
		float Length = 0.f;
	};

	bool IsViewedByLocalPlayer() const;

	/** Direction으로 막히지 않는 거리다. 막히면 면에서 조금 띄운다. */
	float SweepDistance(const FVector& Start, const FVector& Direction, float Distance) const;

	/** Top(어깨 높이)에서 옆과 뒤로 얼마나 비었는지 재고 어깨 간격을 고른다. */
	FRoom MeasureRoom(const FVector& Top, const FPose& Pose) const;

	/** 이동·회전 방향으로 앞선 자리들을 재서 가장 좁은 값을 돌려준다. */
	FRoom MeasurePredictedRoom(const FVector& Top, const FPose& Pose) const;

	FPDCameraBoomLimit HeightLimit;
	FPDCameraBoomLimit SideLimit;
	FPDCameraBoomLimit LengthLimit;
	/** 카메라 좌우 회전 속도(도/초)다. */
	float YawRate = 0.f;
	/** false면 다음 계산에서 보간 없이 바로 맞춘다(처음, 순간 이동, 시점 대상이 바뀐 뒤). */
	bool bCollisionInitialized = false;
};
