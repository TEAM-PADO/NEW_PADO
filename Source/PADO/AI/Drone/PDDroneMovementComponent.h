// 포함 기능
// - 드론 비행 이동. CharacterMovement의 Flying 모드에 지면 위 목표 높이 유지를 더한다(천장 아래로 제한)
// - 내비 기준 발 위치를 드론 바로 아래 지면으로 보고한다. 경로 탐색 시작점, 경로 따라가기의 도착 판정,
//   공용 수색의 같은 층 판단이 지상 AI와 같은 기준으로 동작하고, 드론은 그 경로를 비행 높이에서 따라간다
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PDDroneMovementComponent.generated.h"

UCLASS(ClassGroup=(PD))
class PADO_API UPDDroneMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UPDDroneMovementComponent();

	/**
	 * 드론 바로 아래 지면(WorldStatic·WorldDynamic)이다. 사람·다른 드론은 지면으로 보지 않는다.
	 * 지면을 찾지 못하면 캡슐 바닥에서 비행 높이만큼 아래로 본다. 같은 프레임·같은 위치에서는 한 번만 찾는다.
	 */
	virtual FVector GetActorFeetLocation() const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** 지면에서 캡슐 바닥까지 유지할 높이. 천장이 낮으면 천장 아래로 낮춘다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Drone|Flight", meta=(ClampMin="0.0", Units="cm"))
	float HoverHeight = 250.0f;
	/** 천장과 캡슐 꼭대기 사이에 남길 간격. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Drone|Flight", meta=(ClampMin="0.0", Units="cm"))
	float CeilingClearance = 40.0f;
	/** 천장이 아주 낮아도 지면과 캡슐 바닥 사이에 남길 최소 높이. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Drone|Flight", meta=(ClampMin="0.0", Units="cm"))
	float MinGroundClearance = 30.0f;
	/** 지면을 찾는 최대 거리(캡슐 중심 기준). 이보다 높이 떠 있으면 지면이 없는 것으로 본다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Drone|Flight", meta=(ClampMin="100.0", Units="cm"))
	float GroundTraceDistance = 3000.0f;
	/** 목표 높이와 이 거리 이상 차이 나면 최대 상승·하강 입력을 준다. 가까울수록 입력이 줄어든다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Drone|Flight", meta=(ClampMin="1.0", Units="cm"))
	float AltitudeResponseDistance = 100.0f;
	/** 높이 유지 입력의 최대 크기. 경로·교전 이동 입력과 더해진다(합이 1을 넘으면 엔진이 1로 줄인다). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Drone|Flight", meta=(ClampMin="0.0", ClampMax="1.0"))
	float MaxAltitudeInput = 0.8f;

	/** 캡슐 중심 From 아래의 지면 위치. 찾지 못하면 false. */
	bool FindGround(const FVector& From, FVector& OutGround) const;
	/** 지면 높이 GroundZ와 천장을 고려한 목표 캡슐 바닥 높이. CapsuleCenter는 천장을 찾을 위치다. */
	float ComputeTargetFeetZ(const FVector& CapsuleCenter, float GroundZ) const;
	/** 현재 캡슐 바닥 높이에서 목표 높이로 가는 상하 입력(-MaxInput~MaxInput). */
	static float ComputeAltitudeInput(float CurrentFeetZ, float TargetFeetZ, float ResponseDistance, float MaxInput);
	/** 천장 높이 CeilingZ(없으면 TOptional 비움)를 반영한 목표 캡슐 바닥 높이. 계산만 한다. */
	static float ClampFeetZUnderCeiling(float GroundZ, float DesiredFeetZ, TOptional<float> CeilingZ,
		float CapsuleHeight, float Clearance, float MinClearance);

private:
	FCollisionQueryParams MakeQueryParams() const;
	mutable uint64 CachedGroundFrame = MAX_uint64;
	mutable FVector CachedGroundFrom = FVector::ZeroVector;
	mutable FVector CachedGround = FVector::ZeroVector;
	mutable bool bCachedGroundFound = false;
};
