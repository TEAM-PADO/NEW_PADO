#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "PDTerrainTrace.generated.h"

class UWorld;

/** 도로·인도 액터가 "지형"으로 인정할 대상. */
UENUM(BlueprintType)
enum class EPDTerrainFilter : uint8
{
	/** 레벨에 랜드스케이프가 있으면 LandscapeOnly, 없으면 AnyBlocking으로 동작한다. */
	Auto,
	/** 트레이스에 막히는 첫 번째 물체. 다른 메시 위에 올라갈 수 있다. */
	AnyBlocking,
	/** 랜드스케이프만 지형으로 본다. 다른 메시는 무시한다. */
	LandscapeOnly,
	/** TerrainTag 태그가 붙은 액터나 컴포넌트만 지형으로 본다. */
	TaggedOnly,
};

namespace PDTerrainTrace
{
	/** Auto를 레벨 상태에 맞는 구체적인 필터로 바꾼다. 다른 값은 그대로 돌려준다. 빌드당 한 번만 호출한다. */
	PADO_API EPDTerrainFilter ResolveFilter(const UWorld* World, EPDTerrainFilter Filter);

	/**
	 * WorldPos 위아래로 TraceDistance만큼 라인 트레이스해서 Filter에 맞는 가장 높은 표면의 Z를 구한다.
	 * 필터에 맞지 않는 물체에 막히면 그 컴포넌트를 무시하고 다시 쏜다.
	 */
	PADO_API bool FindGroundZ(const UWorld* World, const FVector& WorldPos, float TraceDistance, ECollisionChannel Channel,
		const FCollisionQueryParams& BaseParams, EPDTerrainFilter Filter, FName Tag, double& OutZ);
}
