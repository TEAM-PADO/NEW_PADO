#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/SplineMeshComponent.h"
#include "PDRoadSplineActor.generated.h"

class USplineComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** 스플라인을 따라 메시를 이어 붙여 도로를 만드는 액터. */
UCLASS(Blueprintable)
class PADO_API APDRoadSplineActor : public AActor
{
	GENERATED_BODY()

public:
	APDRoadSplineActor();

	virtual void OnConstruction(const FTransform& Transform) override;

	/** 도로가 따라갈 경로. 에디터에서 포인트를 편집한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Road")
	TObjectPtr<USplineComponent> RoadSpline;

	/** BP의 컴포넌트 목록에서 선택하고 Static Mesh / Materials를 지정하는 도로 입력. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Road")
	TObjectPtr<UStaticMeshComponent> RoadSource;

	/** RoadSource가 비어 있을 때 사용하는 직접 에셋 입력. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Road")
	TObjectPtr<UStaticMesh> RoadMesh;

	/** 입력 메시의 길이 방향. CitySample 조립 도로는 Y. */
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

	/** 프로퍼티를 코드/블루프린트에서 바꾼 뒤 수동으로 다시 만들 때 사용. */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Road")
	void BuildRoad();
};
