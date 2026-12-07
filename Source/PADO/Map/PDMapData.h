// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Map/Struct/PDMapReferencePoint.h"
#include "Map/Struct/PDMapZone.h"
#include "PDMapData.generated.h"

class UTexture2D;

/**
 * 레이드 지도 하나입니다(UI 문서 §12, L-20). 위에서 본 이미지와, 실제 좌표를 이미지에 맞추는 기준점(3곳 이상)을 둡니다.
 * 기준점으로 월드 XY ↔ 이미지 픽셀 변환(이동·회전·배율)을 만듭니다. 이미지 위쪽이 북쪽(월드 +X)이 아니어도 됩니다.
 */
UCLASS(BlueprintType)
class PADO_API UPDMapData : public UDataAsset
{
	GENERATED_BODY()

public:
	/** 이 지도를 쓰는 레벨입니다. */
	UPROPERTY(EditAnywhere, Category = "Map")
	TSoftObjectPtr<UWorld> Level;

	/** 위에서 본 지도 이미지입니다. 적·상자 위치는 넣지 않습니다. 비어 있으면 격자로 그립니다. */
	UPROPERTY(EditAnywhere, Category = "Map")
	TSoftObjectPtr<UTexture2D> Image;

	/** 이미지 픽셀 크기입니다. 기준점의 픽셀 좌표와 같은 기준입니다. */
	UPROPERTY(EditAnywhere, Category = "Map")
	FIntPoint ImageSize = FIntPoint(2048, 2048);

	/** Mirror the displayed image and all positions vertically. Reference points use the original texture. */
	UPROPERTY(EditAnywhere, Category = "Map")
	bool bFlipVertically = false;

	/** 같은 곳의 월드 XY와 이미지 픽셀입니다. 한 줄에 놓이지 않은 3곳 이상이 필요합니다. 많으면 오차를 고르게 나눕니다. */
	UPROPERTY(EditAnywhere, Category = "Map")
	TArray<FPDMapReferencePoint> ReferencePoints;

	/** 지도에 이름을 적는 구역과, 그 안에 있는 의뢰 대상입니다. */
	UPROPERTY(EditAnywhere, Category = "Map", meta = (TitleProperty = "Name"))
	TArray<FPDMapZone> Zones;

	/** 기준점으로 변환을 만들 수 있는지입니다. */
	bool IsValidMap() const;
	bool WorldToImage(const FVector2D& World, FVector2D& OutPixel) const;
	bool ImageToWorld(const FVector2D& Pixel, FVector2D& OutWorld) const;
	/** 월드 방향을 이미지 방향으로 바꿉니다(길이 1). 화살표 회전에 씁니다. */
	FVector2D WorldDirectionToImage(const FVector2D& Direction) const;
	/** 이미지 안(핑을 찍을 수 있는 곳)인지입니다. */
	bool ContainsWorld(const FVector2D& World) const;

	/** 지금 월드의 지도입니다(`UPDUISettings::Maps`). 없으면 null입니다. */
	static const UPDMapData* FindForWorld(const UWorld* World);

private:
	/** Pixel.X = U·(x, y, 1), Pixel.Y = V·(x, y, 1). Least squares over all reference points. */
	bool Solve(FVector& OutU, FVector& OutV) const;
};
