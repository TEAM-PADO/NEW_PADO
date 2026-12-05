#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDFrontEndGateScene.generated.h"

class APDFieldExitGate;
class UCameraComponent;

/** 메인 메뉴 3D 배경 카메라다. 마우스 위치에 따라 살짝 돌고, 메뉴 페이지에 맞춰 차원문을 가동한다.
 *  게임 시작에서 회전 정렬, 데이터 선택 후 결합, 방 만들기·참가 화면에서 램프 충전 순서다. */
UCLASS()
class PADO_API APDFrontEndGateScene : public AActor
{
	GENERATED_BODY()

public:
	APDFrontEndGateScene();
	virtual void Tick(float DeltaSeconds) override;

	/** 메뉴 페이지를 차원문 단계로 넘긴다. 장면이 있으면 true(배경 이미지 대신 이 장면을 쓴다). */
	static bool NotifyMenuPage(const UObject* WorldContext, FName Page);

	UPROPERTY(VisibleAnywhere, Category = "PADO|FrontEnd")
	TObjectPtr<UCameraComponent> Camera;

	/** 비워 두면 맵에 있는 첫 레이드 차원문을 쓴다(레벨 인스턴스 안의 차원문 포함). */
	UPROPERTY(EditInstanceOnly, Category = "PADO|FrontEnd")
	TObjectPtr<APDFieldExitGate> Gate;

	/** 게임 시작(데이터 선택 화면)에서 멈추는 연출 시간(기본 5초 연출 기준). 회전 정렬이 끝난 시점이다. */
	UPROPERTY(EditAnywhere, Category = "PADO|FrontEnd", meta = (Units = "s")) float AlignedTime = 2.03f;
	/** 데이터를 고른 뒤(방 선택 이후) 멈추는 연출 시간. 결합장치가 다 물린 시점이다. */
	UPROPERTY(EditAnywhere, Category = "PADO|FrontEnd", meta = (Units = "s")) float EngagedTime = 2.93f;
	/** 램프가 비었다가 다 차는 데 걸리는 시간(레이드 충전과 같다) */
	UPROPERTY(EditAnywhere, Category = "PADO|FrontEnd", meta = (Units = "s", ClampMin = "0.1")) float LampFillSeconds = 3.88f;
	/** 뒤로 갈 때 되감는 배속(레이드 닫힘 배속과 같다) */
	UPROPERTY(EditAnywhere, Category = "PADO|FrontEnd", meta = (ClampMin = "0.1")) float RewindRate = 1.45f;

	/** 마우스가 화면 끝에 있을 때 카메라가 도는 각도(좌우, 상하) */
	UPROPERTY(EditAnywhere, Category = "PADO|FrontEnd") FVector2D ParallaxDegrees = FVector2D(1.5, 0.8);
	UPROPERTY(EditAnywhere, Category = "PADO|FrontEnd", meta = (ClampMin = "0.1")) float ParallaxInterpSpeed = 2.5f;

protected:
	virtual void BeginPlay() override;

private:
	friend class FPDFrontEndGateSceneTest;

	float TargetTime = 0.f;
	float CurrentTime = 0.f;
	float TargetCharge = 0.f;
	float CurrentCharge = 0.f;
	FRotator BaseRotation = FRotator::ZeroRotator;
	FVector2D ParallaxOffset = FVector2D::ZeroVector;
};
