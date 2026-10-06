#include "PADO/AbilitySystem/Targeting/PDTargetingCollision.h"

#include "CollisionQueryParams.h"
#include "Components/ActorComponent.h"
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
