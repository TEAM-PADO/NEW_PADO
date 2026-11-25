#pragma once

#include "CoreMinimal.h"
#include "Engine/TargetPoint.h"
#include "PDRaidLootZoneLayout.generated.h"

class UPDRaidLootDefinition;

USTRUCT(BlueprintType)
struct FPDRaidLootZoneBoundary
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "루팅 구역")
	FName ZoneId;
	/** 구역에 포함되는 최대 수평 거리입니다. */
	UPROPERTY(EditAnywhere, Category = "루팅 구역", meta = (ClampMin = "0.01", Units = "m"))
	double MaxDistanceMeters = 0.0;
};

USTRUCT(BlueprintType)
struct FPDRaidLootZoneArea
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "루팅 구역")
	FName ZoneId;
	/** 레이아웃 기준점에서 사각형 중심까지의 월드 XY 오프셋입니다. */
	UPROPERTY(EditAnywhere, Category = "루팅 구역", meta = (Units = "m"))
	FVector2D CenterMeters = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, Category = "루팅 구역", meta = (Units = "m"))
	FVector2D HalfExtentMeters = FVector2D::ZeroVector;
};

/** 서브레벨에서 구역의 사각형 또는 기준점 거리 경계를 지정합니다. */
UCLASS(BlueprintType)
class PADO_API APDRaidLootZoneLayout : public ATargetPoint
{
	GENERATED_BODY()

public:
	/** 사각형을 위에서부터 우선 적용합니다. */
	UPROPERTY(EditAnywhere, Category = "루팅 구역", meta = (TitleProperty = "ZoneId"))
	TArray<FPDRaidLootZoneArea> Areas;
	UPROPERTY(EditAnywhere, Category = "루팅 구역", meta = (TitleProperty = "ZoneId"))
	TArray<FPDRaidLootZoneBoundary> Boundaries;
	/** 사각형과 거리 경계에 속하지 않는 건물의 구역입니다. */
	UPROPERTY(EditAnywhere, Category = "루팅 구역")
	FName OuterZoneId;

	bool IsValidFor(const UPDRaidLootDefinition& Budget) const;
	FName ResolveZone(const FVector& BuildingLocation, const FVector& Origin) const;
};
