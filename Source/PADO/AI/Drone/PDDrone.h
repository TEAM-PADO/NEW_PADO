// 포함 기능
// - 날아다니며 총을 쏘는 적. 총 AI 공용 몸(장비 프리셋·무기 조작·사격 능력·탐조등·사망 연출)에 비행 이동을 붙인다
// - 순찰 경로(배치한 Spline)와 시작 위치(경로가 없을 때 이 주변을 순찰)
// - 엔진음(속도에 따라 피치 변화). 사망 시 멈춘다
// - 탐조등: 순찰은 진행 방향, 교전은 표적을 비추고 순찰 중에는 좌우로 훑는다. 무기를 펼친 동안(교전·수색) 경계 색이다
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/GunAI/PDGunAICharacter.h"
#include "PDDrone.generated.h"

class UAudioComponent;
class USoundAttenuation;
class USoundBase;
class UPDDroneMovementComponent;

UCLASS()
class PADO_API APDDrone : public APDGunAICharacter
{
	GENERATED_BODY()

public:
	explicit APDDrone(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintPure, Category="PADO|AI|Drone")
	UPDDroneMovementComponent* GetDroneMovement() const;

	AActor* GetPatrolRoute() const { return PatrolRoute; }
	/** 시작 위치 바로 아래 지면이다. 경로가 없을 때 이 주변을 순찰한다. */
	FVector GetHomeLocation() const { return HomeLocation; }

	virtual bool UsesHoverAnimation() const override { return true; }

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDDroneSearchLightTest;
#endif
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnDeathPresented() override;

	/** 살아 있는 동안 반복 재생하는 엔진음. 화면이 있는 머신만 재생하고 사망 시 멈춘다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Presentation")
	TObjectPtr<USoundBase> EngineSound;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Presentation")
	TObjectPtr<USoundAttenuation> EngineAttenuation;
	/** 정지 → 최대 비행 속도에서의 엔진음 피치. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Drone|Presentation")
	FVector2D EnginePitchRange = FVector2D(0.9f, 1.2f);
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|AI|Drone|Presentation")
	TObjectPtr<UAudioComponent> EngineAudio;

	/** 레벨에 배치한 순찰 경로. Spline Component를 포함해야 한다. 비우면 시작 위치 주변을 순찰한다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="PADO|AI|Drone")
	TObjectPtr<AActor> PatrolRoute = nullptr;

private:
	FVector HomeLocation = FVector::ZeroVector;
};
