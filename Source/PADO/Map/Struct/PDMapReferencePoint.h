// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "PDMapReferencePoint.generated.h"

/** 지도 이미지와 실제 게임 좌표를 맞추는 기준점입니다(레벨 담당 제공, L-20). 같은 곳의 월드 XY와 이미지 픽셀입니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDMapReferencePoint
{
	GENERATED_BODY()

	/** 월드 좌표(cm). Z는 쓰지 않습니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
	FVector2D World = FVector2D::ZeroVector;

	/** 이미지 픽셀 위치. 왼쪽 위가 (0, 0)입니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
	FVector2D Pixel = FVector2D::ZeroVector;
};
