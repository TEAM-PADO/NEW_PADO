#include "PADO/AbilitySystem/Targeting/PDTargetingCollision.h"

#include "CollisionQueryParams.h"
#include "Components/ActorComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/HitResult.h"
#include "GameFramework/Actor.h"

void PDTargetingCollision::AddIgnoredSourceActors(
	FCollisionQueryParams& QueryParams,
	const AActor& SourceActor,
	const UObject* SourceObject)
{
	QueryParams.AddIgnoredActor(&SourceActor);

	const AActor* SourceObjectActor = Cast<AActor>(SourceObject);
	if (!SourceObjectActor)
	{
		const UActorComponent* SourceComponent =
			Cast<UActorComponent>(SourceObject);
		SourceObjectActor = SourceComponent
			? SourceComponent->GetOwner()
			: nullptr;
	}

	if (SourceObjectActor && SourceObjectActor != &SourceActor)
	{
		QueryParams.AddIgnoredActor(SourceObjectActor);
	}
}

bool PDTargetingCollision::BlocksChannel(const FHitResult& Hit, ECollisionChannel Channel)
{
	const UPrimitiveComponent* Component = Hit.GetComponent();
	return Component && Channel < ECC_MAX &&
		Component->GetCollisionResponseToChannel(Channel) == ECR_Block;
}

bool PDTargetingCollision::IsTargetObjectType(
	const UPrimitiveComponent* Component,
	const FCollisionObjectQueryParams& TargetObjects)
{
	return Component && TargetObjects.IsValid() &&
		(TargetObjects.GetObjectTypesToQuery() &
			ECC_TO_BITFIELD(Component->GetCollisionObjectType())) != 0;
}
