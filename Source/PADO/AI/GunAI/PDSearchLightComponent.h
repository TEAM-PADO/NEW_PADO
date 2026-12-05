// 포함 기능
// - 탐조등. 주인이 넘긴 바라보는 방향(월드)을 따라 돌고, 평상시에는 좌우로 훑는다. 경계 중이면 경계 색으로 바뀌고 훑기를 멈춘다
// - 빛줄기: 이 조명 아래 붙인 첫 번째 스태틱 메시를 원뿔 각도·길이에 맞춰 늘리고, 색·밝기를 메시마다 만든 머티리얼 인스턴스로 맞춘다.
//   볼류메트릭 포그는 해상도가 낮고 움직이는 빛에 잔상이 남아 쓰지 않는다
// - 화면이 있는 머신마다 계산하는 연출이라 복제 값이 없다. 화면이 없는 데디케이티드 서버에서는 끈다
// - 밝기·원뿔 각도(Inner/Outer Cone Angle)·거리(Attenuation Radius)·그림자는 스포트 라이트 기본 설정을 그대로 쓴다
#pragma once

#include "CoreMinimal.h"
#include "Components/SpotLightComponent.h"
#include "PDSearchLightComponent.generated.h"

class UMaterialInstanceDynamic;
class UStaticMeshComponent;

UCLASS(ClassGroup=(PADO), meta=(BlueprintSpawnableComponent))
class PADO_API UPDSearchLightComponent : public USpotLightComponent
{
	GENERATED_BODY()

public:
	UPDSearchLightComponent();

	/** 시작 색과 빛줄기 머티리얼 인스턴스를 준비한다. 주인이 붙일 자리를 정한 뒤(PostInitializeComponents) 한 번 부른다. */
	void InitializeSearchLight();
	/**
	 * 한 프레임 갱신. Look은 월드 기준 바라보는 방향이다. bAlert면 경계 색으로 바뀌고 훑기를 멈춘다.
	 * bActive가 거짓이면(사망 등) 조명과 빛줄기를 끈다.
	 */
	void UpdateSearchLight(float DeltaSeconds, const FRotator& Look, bool bAlert, bool bActive);
	/** 빛줄기 모양을 원뿔 각도·길이에 맞춘다. 주인의 OnConstruction에서 불러 BP 미리보기에도 바로 보이게 한다. */
	void UpdateBeamShape();
	/** 빛줄기로 쓰는 메시(이 조명에 붙은 첫 번째 스태틱 메시). 없으면 조명만 쓴다. */
	UStaticMeshComponent* GetBeam() const;

	/** 바라보는 방향에 각도 보정과 좌우 훑기를 더하고 상하 각도를 제한한 방향. 계산만 한다. */
	static FRotator ComputeAimRotation(const FRotator& Look, const FRotator& Offset, float SweepYawDegrees,
		float MinPitchDegrees, float MaxPitchDegrees);
	/**
	 * 엔진 기본 원뿔(높이 100, 밑면 반지름 50, 꼭짓점 +Z, 피벗 중심)을 조명 기준으로 눕혀
	 * 꼭짓점을 빛 위치에, 밑면을 앞쪽(+X) Length 거리에 두는 상대 변환. 밑면 반지름은 바깥 원뿔 각도 × WidthScale을 따른다.
	 */
	static FTransform ComputeBeamTransform(float OuterConeAngleDegrees, float Length, float WidthScale);

	static const FName BeamColorParameter;
	static const FName BeamIntensityParameter;

	UPROPERTY(EditAnywhere, Category="PADO|SearchLight")
	bool bSearchLightEnabled = true;
	/** 평상시(순찰·경계 훑기) 색. */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight")
	FLinearColor NormalColor = FLinearColor(1.0f, 0.93f, 0.8f);
	/** 경계 중(교전·수색) 색. */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight")
	FLinearColor AlertColor = FLinearColor(1.0f, 0.12f, 0.08f);
	/** 색이 바뀌는 속도. 클수록 빨리 바뀐다. 0이면 바로 바뀐다. */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight", meta=(ClampMin="0.0"))
	float ColorInterpSpeed = 4.0f;
	/** 바라보는 방향을 따라가는 속도. 클수록 빨리 따라간다. 0이면 바로 따라간다. */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight", meta=(ClampMin="0.0"))
	float TurnSpeed = 6.0f;
	/** 바라보는 방향에 더하는 각도(Pitch 음수면 더 아래를 비춘다). */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight")
	FRotator AimOffset = FRotator::ZeroRotator;
	/** 탐조등이 내려가고 올라갈 수 있는 한계(수평 0도 기준). */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight", meta=(ClampMin="-89.0", ClampMax="89.0", Units="deg"))
	float MinPitch = -75.0f;
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight", meta=(ClampMin="-89.0", ClampMax="89.0", Units="deg"))
	float MaxPitch = 20.0f;
	/** 평상시 좌우로 훑는 폭(한쪽 각도)과 빠르기(초당 왕복 횟수). 0이면 훑지 않는다. 경계 중에는 훑지 않는다. */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight", meta=(ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float SweepYaw = 20.0f;
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight", meta=(ClampMin="0.0", Units="Hz"))
	float SweepFrequency = 0.2f;

	/**
	 * 빛줄기를 쓴다. 메시·머티리얼은 이 조명 아래 붙인 스태틱 메시에서 정한다(엔진 원뿔 + M_DroneSearchBeam 계열).
	 * 끝으로 갈수록 흐려지는 정도, 가장자리 부드러움, 벽·바닥과 닿는 곳의 부드러움은 머티리얼 인스턴스에서 바꾼다.
	 */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight|Beam")
	bool bBeamEnabled = true;
	/** 빛줄기 길이. 끝에서 완전히 사라진다. */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight|Beam", meta=(ClampMin="10.0", Units="cm"))
	float BeamLength = 1500.0f;
	/** 빛줄기 폭 배율. 1이면 바깥 원뿔(Outer Cone Angle)과 같은 폭으로 퍼진다. */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight|Beam", meta=(ClampMin="0.05"))
	float BeamWidthScale = 0.8f;
	/** 빛줄기 밝기. 머티리얼의 BeamIntensity에 넣는다. 색은 조명 색을 따른다. */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight|Beam", meta=(ClampMin="0.0"))
	float BeamIntensity = 0.15f;
	/**
	 * 빛줄기를 벽·바닥에서 자른다. 매 프레임 빛 방향으로 선 추적(Visibility)해 처음 막히는 곳까지만 늘인다.
	 * 켜면 BeamLength를 월드 거리(cm)로 보고, 액터를 키워도(스케일) 빛줄기 길이는 그대로 둔다.
	 * 빛 자체가 벽을 넘지 않게 하려면 스포트 라이트의 Cast Shadows도 켠다. 기본은 꺼져 있다(레이드 탐조등은 그대로).
	 */
	UPROPERTY(EditAnywhere, Category="PADO|SearchLight|Beam")
	bool bClipBeamToWalls = false;

private:
	void ApplyColor(const FLinearColor& Color);
	/** bClipBeamToWalls일 때 빛줄기 길이(월드 cm)를 막히는 곳까지로 줄여 메시에 반영한다. */
	void UpdateClippedBeam();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BeamMaterial;
	mutable TWeakObjectPtr<UStaticMeshComponent> CachedBeam;

	FRotator AimRotation = FRotator::ZeroRotator;
	bool bAimInitialized = false;
	FLinearColor CurrentColor = FLinearColor::White;
	/** 좌우 훑기의 세기(0~1). 경계 중이면 0으로, 평상시면 1로 천천히 바뀐다. */
	float SweepWeight = 1.0f;
	float SweepTime = 0.0f;
};
