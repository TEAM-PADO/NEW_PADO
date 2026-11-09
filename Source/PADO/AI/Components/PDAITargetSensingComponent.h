#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDAITargetSensingComponent.generated.h"

class AAIController;
class APDAICharacterBase;
class UAIPerceptionComponent;

/** Perception의 몸통 감지에 더해 머리만 노출된 플레이어도 찾는 공용 AI 시야 수집기. */
UCLASS(ClassGroup=(PD), meta=(BlueprintSpawnableComponent))
class PADO_API UPDAITargetSensingComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	void RememberVisibleTarget(const AActor& Target);
	void MarkTargetLost();
	void ClearLastSeen() { bHasLastSeenLocation = false; }
	bool HasLastSeenLocation() const { return bHasLastSeenLocation; }
	FVector GetLastSeenLocation() const { return LastSeenLocation; }
	FVector GetLastSeenEyeLocation() const { return LastSeenEyeLocation; }
	void RememberNoise(const FVector& Location);
	void ClearNoise() { bHasNoise = false; }
	void ClearLastSeenInvestigation();
	bool HasNoise() const { return bHasNoise; }
	FVector GetNoiseLocation() const { return NoiseLocation; }

	void CollectVisibleTargets(const AAIController& Controller, const APDAICharacterBase& Observer,
		UAIPerceptionComponent& Perception, const AActor* CurrentTarget,
		TFunctionRef<bool(AActor*)> IsHostile, TArray<AActor*>& OutActors) const;
	AActor* SelectNearestTarget(const APDAICharacterBase& Observer, const TArray<AActor*>& Candidates,
		TFunctionRef<bool(AActor*)> IsHostile, bool bAllowDownedFallback = true) const;
private:
	FVector LastSeenLocation = FVector::ZeroVector;
	FVector LastSeenEyeLocation = FVector::ZeroVector;
	bool bHasLastSeenLocation = false;
	FVector NoiseLocation = FVector::ZeroVector;
	bool bHasNoise = false;
	uint32 NoiseRevision = 0;
	uint32 NoiseRevisionAtSightLoss = 0;
};
