#pragma once

#include "CoreMinimal.h"
#include "PDAICoverTypes.generated.h"

UENUM(BlueprintType)
enum class EPDAICoverPosture : uint8
{
	Standing,
	Crouching
};

/**
 * 엄폐 가림 판정의 대표 검사점 6개(머리·몸통 중앙, 좌우 팔꿈치 부근, 좌우 무릎 부근). 관절 중심이 아니라 몸이 드러나는지 보는 위치다.
 * 높이는 후보 발밑에서 해당 자세 캡슐 전체 높이(스케일 적용)에 대한 비율, 좌우 폭은 몸 중심선에서의 거리(cm, 캡슐 스케일만 곱한다)다.
 * 좌우는 위협을 정면으로 바라보는 몸 기준이다(교전 중 컨트롤러가 표적에 초점을 두고 몸을 돌린다).
 */
USTRUCT(BlueprintType)
struct FPDAICoverProbeLayout
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", ClampMax="1.0")) float HeadHeightRatio = 0.9f;
	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", ClampMax="1.0")) float TorsoHeightRatio = 0.5f;
	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", ClampMax="1.0")) float ElbowHeightRatio = 0.6f;
	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", Units="cm")) float ElbowHalfWidthCm = 35.0f;
	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", ClampMax="1.0")) float KneeHeightRatio = 0.28f;
	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", Units="cm")) float KneeHalfWidthCm = 15.0f;
};

USTRUCT(BlueprintType)
struct FPDAICoverSelection
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Cover") FVector HideLocation = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Cover") FVector FireLocation = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Cover") EPDAICoverPosture HidePosture = EPDAICoverPosture::Standing;
};
