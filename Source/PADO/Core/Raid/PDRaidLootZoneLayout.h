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

/** 서브레벨에서 기준점과 가까운 순서의 구역 경계를 지정합니다. */
UCLASS(BlueprintType)
class PADO_API APDRaidLootZoneLayout : public ATargetPoint
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "루팅 구역", meta = (TitleProperty = "ZoneId"))
	TArray<FPDRaidLootZoneBoundary> Boundaries;
	/** 마지막 경계보다 먼 건물의 구역입니다. */
	UPROPERTY(EditAnywhere, Category = "루팅 구역")
	FName OuterZoneId;

	bool IsValidFor(const UPDRaidLootDefinition& Budget) const;
	FName ResolveZone(const FVector& BuildingLocation, const FVector& Origin) const;
};
