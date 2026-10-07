#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"

class AActor;
class UObject;
class UPrimitiveComponent;
struct FCollisionObjectQueryParams;
struct FCollisionQueryParams;
struct FHitResult;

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

	/**
	 * 맞은 충돌체가 판정 채널을 막는지다. 막는 것만 몸체 명중으로 본다.
	 * 캐릭터 캡슐은 Weapon 채널을 지나보내므로 걸러지고 메시의 물리 몸체만 남는다.
	 */
	PADO_API bool BlocksChannel(const FHitResult& Hit, ECollisionChannel Channel);

	/** 컴포넌트의 Object Type이 대상 목록에 있는지다. */
	PADO_API bool IsTargetObjectType(
		const UPrimitiveComponent* Component,
		const FCollisionObjectQueryParams& TargetObjects);
}
