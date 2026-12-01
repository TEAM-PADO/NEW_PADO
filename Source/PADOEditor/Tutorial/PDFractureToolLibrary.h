#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PDFractureToolLibrary.generated.h"

class UGeometryCollection;
class UStaticMesh;

/**
 * 부서지는 오브젝트(APDBreakableActor)의 조각을 만드는 에디터 도구다.
 *
 * 엔진 Dataflow 템플릿(DF_GC_Template_StaticMesh)과 같은 순서로 메시를 컬렉션으로 바꾸고
 * Voronoi로 조각낸다. 템플릿 노드 값은 Python에서 바꿀 수 없어 조각 수를 인자로 받는다.
 * 애셋을 저장하지는 않는다.
 */
UCLASS()
class PADOEDITOR_API UPDFractureToolLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * SourceMesh를 Voronoi 점 SiteCount개로 조각내 Target 내용을 덮어쓴다. Target의 Dataflow 연결은 끊어
	 * 다시 생성할 때 이 결과가 덮이지 않게 한다. 실제 조각 수는 메시 모양에 따라 SiteCount와 다를 수 있다.
	 * 성공하면 새로 생긴 조각 수, 실패하면 -1이다.
	 */
	UFUNCTION(BlueprintCallable, Category = "PADO|Tutorial|Fracture")
	static int32 FractureStaticMeshInto(
		UGeometryCollection* Target,
		UStaticMesh* SourceMesh,
		int32 SiteCount,
		int32 RandomSeed = 0);
};
