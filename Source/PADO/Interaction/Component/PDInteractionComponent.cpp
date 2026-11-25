#include "PADO/Interaction/Component/PDInteractionComponent.h"

#include "CollisionQueryParams.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Core/PDViewPoint.h"
#include "PADO/Interaction/Interface/PDInteractable.h"

UPDInteractionComponent::UPDInteractionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

bool UPDInteractionComponent::TryInteract()
{
	AActor* Owner = GetOwner();
	AActor* Target = nullptr;
	UPrimitiveComponent* AimedComponent = nullptr;
	if (!Owner || !IsOwnerAbleToInteract() || !FindInteractionTarget(Target, AimedComponent))
	{
		return false;
	}

	if (Owner->HasAuthority())
	{
		return InteractWithTarget(Target, AimedComponent);
	}

	// 복제로 식별되지 않는 컴포넌트(각 머신이 따로 만든 시체 탐색용 구 등)는 서버에 null로 도착한다.
	// 보내지 않아야 식별할 수 없다는 경고가 남지 않는다.
	ServerInteract(Target, AimedComponent && AimedComponent->IsSupportedForNetworking() ? AimedComponent : nullptr);
	return true;
}

void UPDInteractionComponent::ServerInteract_Implementation(
	AActor* Target,
	UPrimitiveComponent* AimedComponent)
{
	InteractWithTarget(Target, AimedComponent);
}

bool UPDInteractionComponent::InteractWithTarget(
	AActor* Target,
	UPrimitiveComponent* AimedComponent)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !IsValid(Target) || !IsOwnerAbleToInteract())
	{
		return false;
	}

	// 조준 컴포넌트는 대상 안의 위치를 가리키는 값이다. 다른 액터의 것은 의미가 없다.
	if (AimedComponent && AimedComponent->GetOwner() != Target)
	{
		AimedComponent = nullptr;
	}

	// 먼저 도착한 요청이 대상을 바꿨을 수 있다. 선점된 대상은 여기서 거부된다.
	const FPDInteractionContextStruct Context = MakeContext(AimedComponent);
	UObject* Interactable = ResolveInteractable(Target, Context);
	return Interactable && IPDInteractable::Execute_Interact(Interactable, Context);
}

UObject* UPDInteractionComponent::FindInteractable(
	AActor* Target,
	const FPDInteractionContextStruct& Context)
{
	if (!IsValid(Target))
	{
		return nullptr;
	}

	if (Target->Implements<UPDInteractable>() && IPDInteractable::Execute_CanInteract(Target, Context))
	{
		return Target;
	}

	// 어느 몸에든 붙는 기능(시체 전리품 등)은 컴포넌트가 대상 역할을 한다. 액터가 거절하면 컴포넌트를 본다.
	for (UActorComponent* Component : Target->GetComponents())
	{
		if (IsValid(Component) && Component->Implements<UPDInteractable>() &&
			IPDInteractable::Execute_CanInteract(Component, Context))
		{
			return Component;
		}
	}
	return nullptr;
}

bool UPDInteractionComponent::FindInteractionTarget(
	AActor*& OutTarget,
	UPrimitiveComponent*& OutAimedComponent) const
{
	OutTarget = nullptr;
	OutAimedComponent = nullptr;

	const UWorld* World = GetWorld();
	const FPDInteractionContextStruct BaseContext = MakeContext(nullptr);
	if (!World || !BaseContext.Instigator || InteractionReach <= 0.0f)
	{
		return false;
	}

	// 시선 Sweep만으로는 바닥에 놓인 대상을 고를 수 없다. 시점이 캐릭터 중심
	// 높이에서 수평으로 나가는 동안 바닥의 아이템은 그보다 한참 아래에 있어서
	// 스쳐 지나간다. 그래서 시선에 걸린 것이 없으면 가장 가까운 후보를 고른다.
	return FindAimedTarget(*World, BaseContext, OutTarget, OutAimedComponent) ||
		FindNearestTarget(*World, InteractionReach, true,
			[this, &BaseContext](AActor* Candidate, UPrimitiveComponent* Component)
			{
				FPDInteractionContextStruct Context = BaseContext;
				Context.AimedComponent = Component;
				return ResolveInteractable(Candidate, Context) != nullptr;
			}, OutTarget, OutAimedComponent);
}

bool UPDInteractionComponent::FindInteractionPreviewTarget(float PreviewReach,
	TFunctionRef<bool(AActor*, UPrimitiveComponent*)> AcceptTarget, AActor*& OutTarget) const
{
	OutTarget = nullptr;
	const UWorld* World = GetWorld();
	if (!World || !GetOwner() || !IsOwnerAbleToInteract() || !FMath::IsFinite(PreviewReach) ||
		!FMath::IsFinite(InteractionReach) || InteractionReach <= 0.f || PreviewReach <= InteractionReach)
	{
		return false;
	}

	UPrimitiveComponent* Component = nullptr;
	return FindNearestTarget(*World, PreviewReach, false, AcceptTarget, OutTarget, Component);
}

float UPDInteractionComponent::GetDistanceToTarget(const AActor* Target) const
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Target)
	{
		return TNumericLimits<float>::Max();
	}

	float NearestDistance = TNumericLimits<float>::Max();
	bool bMeasured = false;
	const FVector Origin = Owner->GetActorLocation();
	Target->ForEachComponent<UPrimitiveComponent>(
		false,
		[&](const UPrimitiveComponent* Component)
		{
			if (!Component->IsCollisionEnabled())
			{
				return;
			}

			FVector ClosestPoint;
			const float Distance = Component->GetDistanceToCollision(Origin, ClosestPoint);
			if (Distance >= 0.0f)
			{
				NearestDistance = FMath::Min(NearestDistance, Distance);
				bMeasured = true;
			}
		});

	return bMeasured
		? NearestDistance
		: FVector::Dist(Origin, Target->GetActorLocation());
}

bool UPDInteractionComponent::CanReachTarget(const AActor* Target) const
{
	return IsValid(Target) && CanReachInteractionPoint(Target, nullptr, Target->GetActorLocation());
}

bool UPDInteractionComponent::CanReachTargetComponent(const UPrimitiveComponent* Component, const FVector& SightPoint) const
{
	return IsValid(Component) && Component->IsCollisionEnabled()
		&& CanReachInteractionPoint(Component->GetOwner(), Component, SightPoint);
}

bool UPDInteractionComponent::CanReachInteractionPoint(const AActor* Target,
	const UPrimitiveComponent* Component, const FVector& SightPoint) const
{
	const AActor* Owner = GetOwner();
	const UWorld* World = GetWorld();
	if (!Owner || !World || !IsValid(Target) || Target == Owner || !IsOwnerAbleToInteract() ||
		!FMath::IsFinite(InteractionReach) || InteractionReach <= 0.0f)
	{
		return false;
	}

	const float Distance = Component ? GetDistanceToComponent(*Component) : GetDistanceToTarget(Target);
	// 카메라가 벽 밖으로 나와도 몸에서 가려진 아이템은 줍지 않는다.
	const APDCharacterBase* Character = Cast<APDCharacterBase>(Owner);
	const FVector Start = Character ? Character->GetPawnViewLocation() : Owner->GetActorLocation();
	if (Distance > InteractionReach || Start.ContainsNaN() || SightPoint.ContainsNaN())
	{
		return false;
	}

	FCollisionQueryParams SightParams(SCENE_QUERY_STAT(PDInteractionSight), false, Owner);
	if (Component)
	{
		SightParams.AddIgnoredComponent(Component);
	}
	else
	{
		SightParams.AddIgnoredActor(Target);
	}
	return !World->LineTraceTestByChannel(Start, SightPoint, ECC_Visibility, SightParams);
}

FPDInteractionContextStruct UPDInteractionComponent::MakeContext(
	UPrimitiveComponent* AimedComponent) const
{
	FPDInteractionContextStruct Context;
	Context.Instigator = Cast<APDCharacterBase>(GetOwner());
	Context.AimedComponent = AimedComponent;
	return Context;
}

UObject* UPDInteractionComponent::ResolveInteractable(
	AActor* Target,
	const FPDInteractionContextStruct& Context) const
{
	return IsValid(Target) && Context.Instigator && Target != Context.Instigator.Get()
		? FindInteractable(Target, Context)
		: nullptr;
}

bool UPDInteractionComponent::FindAimedTarget(
	const UWorld& World,
	const FPDInteractionContextStruct& BaseContext,
	AActor*& OutTarget,
	UPrimitiveComponent*& OutAimedComponent) const
{
	AActor* Owner = GetOwner();
	FVector ViewLocation;
	FRotator ViewRotation;
	PDViewPoint::GetActorViewPoint(*Owner, ViewLocation, ViewRotation);
	const FVector TraceEnd = ViewLocation + ViewRotation.Vector() * TraceDistance;

	FCollisionQueryParams QueryParams(TEXT("PDInteractTrace"), false, Owner);
	TArray<FHitResult> Hits;
	World.SweepMultiByChannel(
		Hits,
		ViewLocation,
		TraceEnd,
		FQuat::Identity,
		ECC_Visibility,
		FCollisionShape::MakeSphere(TraceRadius),
		QueryParams);

	// Sweep 결과는 시작점에서 가까운 순서다. 카메라가 캐릭터 뒤에 있으므로
	// 먼저 걸리는 것이 곧 시선상 가장 앞의 후보다.
	for (const FHitResult& Hit : Hits)
	{
		AActor* Candidate = Hit.GetActor();
		FPDInteractionContextStruct Context = BaseContext;
		Context.AimedComponent = Hit.GetComponent();
		if (GetDistanceToTarget(Candidate) <= InteractionReach &&
			ResolveInteractable(Candidate, Context))
		{
			OutTarget = Candidate;
			OutAimedComponent = Hit.GetComponent();
			return true;
		}
	}

	return false;
}

bool UPDInteractionComponent::FindNearestTarget(
	const UWorld& World,
	float Reach,
	bool bIncludePawns,
	TFunctionRef<bool(AActor*, UPrimitiveComponent*)> AcceptTarget,
	AActor*& OutTarget,
	UPrimitiveComponent*& OutAimedComponent) const
{
	AActor* Owner = GetOwner();
	FCollisionQueryParams QueryParams(TEXT("PDInteractOverlap"), false, Owner);
	TArray<FOverlapResult> Overlaps;
	World.OverlapMultiByChannel(
		Overlaps,
		Owner->GetActorLocation(),
		FQuat::Identity,
		ECC_Visibility,
		FCollisionShape::MakeSphere(Reach),
		QueryParams);

	// Pawn 캡슐은 기본 프로필에서 Visibility를 무시한다. 빈사 동료는 그
	// 설정을 바꾸지 않고 Pawn 객체 검사로도 찾는다. 유효성·거리·벽 검사는
	// 대상의 HealthComponent가 판단한다.
	if (bIncludePawns)
	{
		TArray<FOverlapResult> PawnOverlaps;
		World.OverlapMultiByObjectType(
			PawnOverlaps,
			Owner->GetActorLocation(),
			FQuat::Identity,
			FCollisionObjectQueryParams(ECC_Pawn),
			FCollisionShape::MakeSphere(Reach),
			QueryParams);
		Overlaps.Append(PawnOverlaps);
	}

	// 한 대상의 여러 컴포넌트가 걸릴 수 있다. 컴포넌트 단위로 가장 가까운 것을 고른다.
	float NearestDistance = TNumericLimits<float>::Max();
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Candidate = Overlap.GetActor();
		UPrimitiveComponent* Component = Overlap.GetComponent();
		if (!Component || !IsValid(Candidate))
		{
			continue;
		}

		const float Distance = GetDistanceToComponent(*Component);
		if (Distance > Reach || Distance >= NearestDistance)
		{
			continue;
		}

		if (AcceptTarget(Candidate, Component))
		{
			NearestDistance = Distance;
			OutTarget = Candidate;
			OutAimedComponent = Component;
		}
	}

	return OutTarget != nullptr;
}

float UPDInteractionComponent::GetDistanceToComponent(
	const UPrimitiveComponent& Component) const
{
	const FVector Origin = GetOwner()->GetActorLocation();
	FVector ClosestPoint;
	const float Distance = Component.GetDistanceToCollision(Origin, ClosestPoint);

	// 충돌체가 없어 잴 수 없으면(-1) 컴포넌트 위치로 잰다.
	return Distance >= 0.0f
		? Distance
		: FVector::Dist(Origin, Component.GetComponentLocation());
}

bool UPDInteractionComponent::IsOwnerAbleToInteract() const
{
	// 빈사·사망한 몸은 줍거나 타지 않는다. 쓰러지기 직전에 보낸 요청이 늦게 도착해도 거부한다.
	const APDCharacterBase* Character = Cast<APDCharacterBase>(GetOwner());
	return !Character || Character->IsAlive();
}

void UPDInteractionComponent::ReleaseInteract()
{
    if (GetOwner()->HasAuthority()) ServerReleaseInteract_Implementation();
    else ServerReleaseInteract();
}

void UPDInteractionComponent::ServerReleaseInteract_Implementation()
{
    if (APDCharacterBase* Body = Cast<APDCharacterBase>(GetOwner()))
    {
        Body->GetHealthComponent()->CancelRevive();
    }
}
