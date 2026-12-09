// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "PDMapZone.generated.h"

/**
 * 지도에 이름을 적는 구역입니다. 의뢰 대상이 이 구역에 있으면, 그 의뢰를 수락한 동안 지도에 원을 그립니다.
 * 정확한 위치 대신 범위만 알려 줍니다(사냥 대상처럼 움직이거나 무작위로 나오는 대상).
 */
USTRUCT(BlueprintType)
struct PADO_API FPDMapZone
{
	GENERATED_BODY()

	/** 지도 안에서 고유한 값입니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
	FName Id;

	/** 지도에 적는 이름입니다. 비우면 이름을 적지 않습니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
	FText Name;

	/** 구역 가운데의 월드 XY(cm)입니다. 이름과 원의 중심입니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
	FVector2D Center = FVector2D::ZeroVector;

	/** 의뢰 원의 반지름(cm)입니다. 0이면 원을 그리지 않습니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin = "0", Units = "cm"))
	float Radius = 0.f;

	/** 이 구역에 있는 의뢰 대상(DT_QuestTargets의 행 이름)입니다. 진행 중인 목표가 하나라도 가리키면 원을 그립니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
	TArray<FName> QuestTargets;
};
