#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/SplineMeshComponent.h"
#include "PDTerrainTrace.h"
#include "PDRaidRoadSplineActor.generated.h"

class USplineComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** Raid/JGE 전용 도로 스플라인. 기존 APDRoadSplineActor와 독립적으로 사용한다. */
UCLASS(Blueprintable)
class PADO_API APDRaidRoadSplineActor : public AActor
{
	GENERATED_BODY()

public:
	APDRaidRoadSplineActor();

	virtual void OnConstruction(const FTransform& Transform) override;

	/** 도로가 따라갈 경로. 에디터에서 포인트를 편집한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Road")
	TObjectPtr<USplineComponent> RoadSpline;

	/** BP에서 Static Mesh / Materials와 상대 회전·양수 스케일을 지정하는 도로 입력. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Road")
	TObjectPtr<UStaticMeshComponent> RoadSource;

	/** RoadSource가 비어 있을 때 사용하는 직접 에셋 입력. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road")
	TObjectPtr<UStaticMesh> RoadMesh;

	/** RoadSource 회전을 적용한 뒤의 길이 방향. CitySample 조립 도로는 Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road")
	TEnumAsByte<ESplineMeshAxis::Type> ForwardAxis = ESplineMeshAxis::X;

	/** 도로 폭(cm). 0이면 메시 원래 폭을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road", meta = (ClampMin = "0.0", Units = "cm"))
	float RoadWidth = 0.0f;

	/** 한 구간의 최대 길이(cm). 0이면 메시 원래 길이를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road", meta = (ClampMin = "0.0", Units = "cm"))
	float SegmentLength = 0.0f;

	/** 접합부의 총 겹침 길이(cm). 양쪽 구간이 절반씩 연장되며 열린 경로의 양 끝은 유지한다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road", meta = (ClampMin = "0.0", Units = "cm"))
	float JoinOverlap = 0.0f;

	/** 도로를 위아래로 띄우는 높이(cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road", meta = (Units = "cm"))
	float HeightOffset = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road")
	bool bEnableCollision = true;

	/** 켜면 스플라인 높이를 무시하고 아래 지형(언덕)에 라인 트레이스로 맞춰 도로가 휘어진다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road|Terrain")
	bool bConformToTerrain = false;

	/** 지형 맞춤 시 구간 최대 길이(cm). 짧을수록 굴곡을 정밀하게 따라가지만 구간 수가 늘어난다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road|Terrain", meta = (EditCondition = "bConformToTerrain", ClampMin = "10.0", Units = "cm"))
	float TerrainSegmentLength = 100.0f;

	/** 지형 표면 위로 도로를 띄우는 높이(cm). 지형이 도로를 뚫고 나오거나 깜빡이면 올린다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road|Terrain", meta = (EditCondition = "bConformToTerrain", Units = "cm"))
	float TerrainClearance = 5.0f;

	/** 스플라인 점 위/아래로 지형을 찾는 트레이스 거리(cm). 스플라인이 지형에서 이보다 멀면 맞춰지지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road|Terrain", meta = (EditCondition = "bConformToTerrain", ClampMin = "1.0", Units = "cm"))
	float TerrainTraceDistance = 5000.0f;

	/** 지형을 찾을 때 사용할 트레이스 채널. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road|Terrain", meta = (EditCondition = "bConformToTerrain"))
	TEnumAsByte<ECollisionChannel> TerrainTraceChannel = ECC_Visibility;

	/** 무엇을 지형으로 볼지. 다른 메시 위에 올라가면 LandscapeOnly나 TaggedOnly로 바꾼다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road|Terrain", meta = (EditCondition = "bConformToTerrain"))
	EPDTerrainFilter TerrainFilter = EPDTerrainFilter::Auto;

	/** TaggedOnly일 때 지형으로 인정할 태그. 지형 액터나 컴포넌트에 같은 태그를 붙인다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road|Terrain", meta = (EditCondition = "bConformToTerrain && TerrainFilter == EPDTerrainFilter::TaggedOnly", EditConditionHides))
	FName TerrainTag = TEXT("Terrain");

	/** 프로퍼티를 코드/블루프린트에서 바꾼 뒤 수동으로 다시 만들 때 사용. */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Road")
	void BuildRoad();

private:
	/** 에디터에서 회전한 형상을 보관한다. 배치한 액터와 함께 저장·쿠킹되며 구간들이 공유한다. */
	UPROPERTY(Instanced)
	TObjectPtr<UStaticMesh> RotatedSourceMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> RotationSourceMesh;

	UPROPERTY()
	FTransform CachedSourceTransform;

	UPROPERTY()
	FGuid CachedSourceLightingGuid;

	UStaticMesh* ResolveRotatedSourceMesh(UStaticMesh* SourceMesh, const FTransform& SourceTransform);
};
