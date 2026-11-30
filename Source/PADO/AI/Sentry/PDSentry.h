// 포함 기능
// - 제자리에서 플레이어를 쏘는 설치형 경계 포탑. 총 AI 공용 몸(장비 프리셋·무기 조작·사격 능력·탐조등·사망 연출)을 쓴다
// - 몸은 배치한 자리에서 움직이지 않는다(이동 모드 없음·중력 없음). 넉백(LaunchCharacter)을 받지 않는다
// - 포탑: 컨트롤러가 준 목표 방향으로 좌우·상하 각각 초당 한계 속도로 돈다. 배치 정면 기준 좌우 허용 폭(배치마다)과 상하 한계가 있다.
//   서버가 돌리고 복제하며, 시야·사격·탐조등·ABP 총 조준이 모두 이 방향을 쓴다
// - 임시 외형은 드론 메시라 포탑 좌우 회전만큼 메시 전체를 돌린다(전용 포탑 메시는 끄고 ABP에서 포탑 회전 값을 읽는다)
// - 탐조등은 포탑 방향을 비추고, 교전·경계 중이면 경계 색이다. 포탑 자체가 훑으므로 탐조등 자체 훑기는 기본으로 끈다
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/GunAI/PDGunAICharacter.h"
#include "PDSentry.generated.h"

UCLASS()
class PADO_API APDSentry : public APDGunAICharacter
{
	GENERATED_BODY()

public:
	explicit APDSentry(const FObjectInitializer& ObjectInitializer);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	/** 설치형이라 넉백·발사체 밀어내기를 받지 않는다. */
	virtual void LaunchCharacter(FVector LaunchVelocity, bool bXYOverride, bool bZOverride) override {}

	/** 포탑 방향(월드). 몸은 수평으로 놓는다고 보고 몸의 Yaw만 더한다. */
	virtual FRotator GetLookRotation() const override;
	virtual bool IsSearchLightAlert() const override { return bAlerted; }
	/** 메시를 포탑과 함께 돌리면 ABP 총 조준은 높이만 남는다. */
	virtual FRotator GetAimReferenceRotation() const override;

	/** 배치 정면 기준 포탑 방향(Pitch 위가 +, Yaw 오른쪽이 +). 모든 머신. */
	UFUNCTION(BlueprintPure, Category="PADO|AI|Sentry")
	FRotator GetTurretLocalRotation() const { return TurretRotation; }
	FRotator GetTurretTargetLocal() const { return TurretTarget; }

	/**
	 * 서버만. 포탑 목표 방향(월드). 허용 범위로 자른 뒤 SpeedScale(0~1)을 곱한 속도로 돈다.
	 * 다음 목표가 올 때까지 이 목표를 유지한다.
	 */
	void SetTurretTargetWorld(const FRotator& WorldRotation, float SpeedScale = 1.0f);
	/** 서버만. 배치 정면 기준 목표 방향. */
	void SetTurretTargetLocal(const FRotator& LocalRotation, float SpeedScale = 1.0f);
	/** 포탑이 목표에서 이 각도 안에 있다(좌우·상하 각각). */
	bool HasTurretReachedTarget(float ToleranceDegrees) const;
	/** 좌우 허용 폭이 360도라 어느 방향으로든 돌 수 있다. */
	bool CanTurretTurnFreely() const { return YawArc >= 359.9f; }
	float GetYawArc() const { return YawArc; }

	/** 서버만. 교전·경계 중이다(탐조등 경계 색). */
	void SetAlerted(bool bInAlerted);
	bool IsAlerted() const { return bAlerted; }

	/** 서버는 목표로, 클라이언트는 복제된 방향으로 포탑을 한 프레임 돌린다. Tick이 부르고 시험이 직접 부른다. */
	void UpdateTurret(float DeltaSeconds);

	/** 배치 정면 기준 방향을 허용 범위로 자른다. 좌우 폭이 360도면 좌우는 자르지 않는다. 계산만 한다. */
	static FRotator ClampTurretRotation(const FRotator& LocalRotation, float YawArcDegrees, float MinPitchDegrees,
		float MaxPitchDegrees);
	/**
	 * Current에서 Target으로 좌우·상하 각각 초당 한계 각도만큼 돈다. bWrapYaw면 짧은 쪽으로 돌고,
	 * 아니면 허용 범위 안쪽으로만 돈다(뒤쪽 금지 구역을 지나지 않는다). 계산만 한다.
	 */
	static FRotator StepTurretRotation(const FRotator& Current, const FRotator& Target, float YawSpeed, float PitchSpeed,
		float DeltaSeconds, bool bWrapYaw);

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDSentryBodyTest;
	friend class FPDSentryBehaviorTest;
	friend class FPDSentryAttackTest;
#endif
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 좌우로 도는 속도(초당 각도). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Sentry|Turret", meta=(ClampMin="1.0", Units="deg"))
	float TraverseSpeed = 90.0f;
	/** 위아래로 도는 속도(초당 각도). 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Sentry|Turret", meta=(ClampMin="1.0", Units="deg"))
	float ElevationSpeed = 60.0f;
	/** 배치 정면(액터 화살표) 기준 좌우로 돌 수 있는 전체 폭. 360이면 제한이 없다. 벽에 붙인 포탑은 180 등으로 줄인다. */
	UPROPERTY(EditAnywhere, Category="PADO|AI|Sentry|Turret", meta=(ClampMin="0.0", ClampMax="360.0", Units="deg"))
	float YawArc = 360.0f;
	/** 포탑이 내려가고 올라갈 수 있는 한계(수평 0도 기준). */
	UPROPERTY(EditAnywhere, Category="PADO|AI|Sentry|Turret", meta=(ClampMin="-89.0", ClampMax="89.0", Units="deg"))
	float MinTurretPitch = -45.0f;
	UPROPERTY(EditAnywhere, Category="PADO|AI|Sentry|Turret", meta=(ClampMin="-89.0", ClampMax="89.0", Units="deg"))
	float MaxTurretPitch = 45.0f;
	/** 포탑 좌우 회전만큼 메시 전체를 돌린다(임시 외형용). 전용 포탑 메시는 끄고 ABP에서 Get Turret Local Rotation을 읽는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Sentry|Turret")
	bool bRotateMeshWithTurret = true;

private:
	void ApplyMeshTurretRotation();

	/** 서버가 정하는 포탑 방향(배치 정면 기준). 클라이언트는 이 값을 같은 속도 한계로 따라간다. */
	UPROPERTY(Replicated)
	FRotator ReplicatedTurretRotation = FRotator::ZeroRotator;
	UPROPERTY(Replicated)
	bool bAlerted = false;

	FRotator TurretRotation = FRotator::ZeroRotator;
	FRotator TurretTarget = FRotator::ZeroRotator;
	float TurretSpeedScale = 1.0f;
	FTransform MeshBaseTransform = FTransform::Identity;
	bool bMeshBaseCached = false;
};
