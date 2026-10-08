#include "PADO/AbilitySystem/Targeting/PDEventOrSelfTargeting.h"

#include "GameFramework/Actor.h"

bool UPDEventOrSelfTargeting::Validate(FString& OutError) const
{
	if (!Super::Validate(OutError))
	{
		return false;
	}

	if (MaxTargetDistance <= 0.0f)
	{
		OutError = TEXT("MaxTargetDistance는 0보다 커야 합니다.");
		return false;
	}

	return true;
}

bool UPDEventOrSelfTargeting::IsActivationTargetInRange(
	const AActor& SourceActor,
	const AActor& Target) const
{
	return &SourceActor == &Target ||
		FVector::Dist(SourceActor.GetActorLocation(), Target.GetActorLocation()) <= MaxTargetDistance;
}

void UPDEventOrSelfTargeting::GatherTargets(
	const FPDActionTargetingContext& Context,
	FPDActionTargetingResult& OutResult) const
{
	// 이벤트 대상이 없으면 자신이다. 이벤트 대상이 진행 중에 사라졌는지는 행동이 먼저 본다.
	AActor* TargetActor = Context.ActivationTarget ? Context.ActivationTarget : Context.SourceActor;
	if (!IsValid(TargetActor))
	{
		return;
	}

	FPDActionTarget& Target = OutResult.Targets.AddDefaulted_GetRef();
	Target.Actor = TargetActor;
	if (Context.ActivationTarget)
	{
		Target.HitResult = Context.ActivationHitResult;
		Target.bHasHitResult = Context.bHasActivationHitResult;
	}
}
