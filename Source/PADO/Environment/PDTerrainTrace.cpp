#include "PDTerrainTrace.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Components/PrimitiveComponent.h"

namespace
{
	/** 필터에 안 맞는 물체를 뚫고 다시 쏘는 최대 횟수. */
	constexpr int32 MaxRetraces = 16;

	bool PassesFilter(const FHitResult& Hit, EPDTerrainFilter Filter, FName Tag)
	{
		const AActor* Actor = Hit.GetActor();
		const UPrimitiveComponent* Component = Hit.GetComponent();
		switch (Filter)
		{
		case EPDTerrainFilter::LandscapeOnly:
		{
			// Landscape 모듈 의존 없이 클래스 경로로 판별한다. 스트리밍 프록시도 LandscapeProxy의 자식이다.
			static const UClass* LandscapeProxyClass = FindObject<UClass>(nullptr, TEXT("/Script/Landscape.LandscapeProxy"));
			return LandscapeProxyClass && Actor && Actor->IsA(LandscapeProxyClass);
		}
		case EPDTerrainFilter::TaggedOnly:
			return !Tag.IsNone()
				&& ((Actor && Actor->ActorHasTag(Tag)) || (Component && Component->ComponentHasTag(Tag)));
		default:
			return true;
		}
	}
}

EPDTerrainFilter PDTerrainTrace::ResolveFilter(const UWorld* World, EPDTerrainFilter Filter)
{
	if (Filter != EPDTerrainFilter::Auto)
	{
		return Filter;
	}
	static const UClass* LandscapeProxyClass = FindObject<UClass>(nullptr, TEXT("/Script/Landscape.LandscapeProxy"));
	if (World && LandscapeProxyClass)
	{
		for (TActorIterator<AActor> It(World, const_cast<UClass*>(LandscapeProxyClass)); It; ++It)
		{
			return EPDTerrainFilter::LandscapeOnly;
		}
	}
	return EPDTerrainFilter::AnyBlocking;
}

bool PDTerrainTrace::FindGroundZ(const UWorld* World, const FVector& WorldPos, float TraceDistance, ECollisionChannel Channel,
	const FCollisionQueryParams& BaseParams, EPDTerrainFilter Filter, FName Tag, double& OutZ)
{
	if (!World)
	{
		return false;
	}

	FCollisionQueryParams Params = BaseParams;
	const FVector Start = WorldPos + FVector(0, 0, TraceDistance);
	const FVector End = WorldPos - FVector(0, 0, TraceDistance);
	for (int32 Attempt = 0; Attempt < MaxRetraces; ++Attempt)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, Start, End, Channel, Params))
		{
			return false;
		}
		if (PassesFilter(Hit, Filter, Tag))
		{
			OutZ = Hit.ImpactPoint.Z;
			return true;
		}
		const UPrimitiveComponent* Component = Hit.GetComponent();
		if (!Component)
		{
			return false;
		}
		Params.AddIgnoredComponent(Component);
	}
	return false;
}
