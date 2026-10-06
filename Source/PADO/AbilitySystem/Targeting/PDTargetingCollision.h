#pragma once

#include "CoreMinimal.h"

class AActor;
class UObject;
struct FCollisionQueryParams;

namespace PDTargetingCollision
{
	/**
	 * 행동 판정이 맞히지 않을 자기 쪽 액터를 무시 목록에 넣는다. 행동 주체와
	 * 소스 오브젝트를 가진 액터(손에 든 아이템 등)다.
	 */
	PADO_API void AddIgnoredSourceActors(
		FCollisionQueryParams& QueryParams,
		const AActor& SourceActor,
		const UObject* SourceObject);
}
