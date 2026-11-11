#include "PDAITargetSensingComponent.h"

#include "PADO/AI/PDAICharacterBase.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "AIController.h"
#include "AIHelpers.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"
#include "Perception/AISenseConfig_Sight.h"
#include "GameFramework/PlayerController.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "VisualLogger/VisualLogger.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDAISight, Log, All);

void UPDAITargetSensingComponent::RememberVisibleTarget(const AActor& Target)
{
	LastSeenLocation = Target.GetActorLocation();
	FRotator EyeRotation;
	Target.GetActorEyesViewPoint(LastSeenEyeLocation, EyeRotation);
	bHasLastSeenLocation = false;
}

void UPDAITargetSensingComponent::MarkTargetLost()
{
	bHasLastSeenLocation = true;
	NoiseRevisionAtSightLoss = NoiseRevision;
}

void UPDAITargetSensingComponent::RememberNoise(const FVector& Location)
{
	NoiseLocation = Location;
	bHasNoise = true;
	++NoiseRevision;
}

void UPDAITargetSensingComponent::ClearLastSeenInvestigation()
{
	bHasLastSeenLocation = false;
	if (NoiseRevision == NoiseRevisionAtSightLoss) bHasNoise = false;
}

void UPDAITargetSensingComponent::CollectVisibleTargets(const AAIController& Controller,
	const APDAICharacterBase& Observer, UAIPerceptionComponent& Perception, const AActor* CurrentTarget,
	TFunctionRef<bool(AActor*)> IsHostile, TArray<AActor*>& OutActors) const
{
	OutActors.Reset();
	Perception.GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), OutActors);
	const UAISenseConfig_Sight* SightConfig = Perception.GetSenseConfig<UAISenseConfig_Sight>();
	if (!SightConfig || !Perception.IsRegistered() ||
		!Perception.IsSenseEnabled(SightConfig->GetSenseImplementation())) return;

	FVector ObserverEye;
	FRotator ObserverRotation;
	Observer.GetActorEyesViewPoint(ObserverEye, ObserverRotation);
	const FVector SightDirection = ObserverRotation.Vector();
	const float VisionCos = FMath::Cos(FMath::DegreesToRadians(
		FMath::Clamp(SightConfig->PeripheralVisionAngleDegrees, 0.0f, 180.0f)));
	FCollisionQueryParams HeadParams(SCENE_QUERY_STAT(PDAIHeadSight), true, &Observer);
	HeadParams.AddIgnoredActor(&Controller);
	TArray<AActor*> AttachedActors;
	Observer.GetAttachedActors(AttachedActors, true, true);
	HeadParams.AddIgnoredActors(AttachedActors);
	UWorld* World = Controller.GetWorld();
	if (!World) return;
	for (FConstPlayerControllerIterator PlayerIt = World->GetPlayerControllerIterator(); PlayerIt; ++PlayerIt)
	{
		const APlayerController* Player = PlayerIt->Get();
		APDCharacterBase* PlayerBody = Cast<APDCharacterBase>(Player ? Player->GetPawn() : nullptr);
		if (!IsValid(PlayerBody) || OutActors.Contains(PlayerBody) || !IsHostile(PlayerBody)) continue;
		const UPDHealthComponent* PlayerHealth = PlayerBody->GetHealthComponent();
		if ((PlayerHealth && PlayerHealth->IsDead()) || !FAISenseAffiliationFilter::ShouldSenseTeam(
			&Controller, *PlayerBody, SightConfig->DetectionByAffiliation.GetAsFlags())) continue;
		const float DetectionRadius = CurrentTarget == PlayerBody ? SightConfig->LoseSightRadius : SightConfig->SightRadius;
		if (!FAISystem::CheckIsTargetInSightCone(ObserverEye, SightDirection, VisionCos,
			SightConfig->PointOfViewBackwardOffset, FMath::Square(SightConfig->NearClippingRadius),
			FMath::Square(DetectionRadius), PlayerBody->GetActorLocation()))
		{
#if ENABLE_VISUAL_LOG
			if (FVisualLogger::IsRecording())
			{
				const FVector ConeOrigin = ObserverEye - SightDirection * SightConfig->PointOfViewBackwardOffset;
				const double Distance = FVector::Dist(ConeOrigin, PlayerBody->GetActorLocation());
				UE_VLOG(&Observer, LogPDAISight, Log, TEXT("%s: %s (distance %.0f / %.0f cm, view yaw %.0f, half angle %.0f)"),
					*GetNameSafe(PlayerBody), Distance < SightConfig->NearClippingRadius || Distance > DetectionRadius
						? TEXT("Outside sight distance") : TEXT("Outside sight angle"),
					Distance, DetectionRadius, ObserverRotation.Yaw, SightConfig->PeripheralVisionAngleDegrees);
			}
#endif
			continue;
		}

		FVector HeadLocation;
		FRotator HeadRotation;
		PlayerBody->GetActorEyesViewPoint(HeadLocation, HeadRotation);
		USkeletalMeshComponent* HeadMesh = PlayerHealth ? PlayerHealth->GetRagdollMesh() : nullptr;
		if (!HeadMesh) HeadMesh = PlayerBody->GetMesh();
		if (HeadMesh && HeadMesh->DoesSocketExist(TEXT("head"))) HeadLocation = HeadMesh->GetSocketLocation(TEXT("head"));
		FHitResult HeadHit;
		const bool bBlocked = World->LineTraceSingleByChannel(HeadHit, ObserverEye, HeadLocation, ECC_Visibility, HeadParams);
		const AActor* HitActor = HeadHit.GetActor();
		if (!bBlocked || HitActor == PlayerBody || (HitActor && HitActor->IsOwnedBy(PlayerBody)))
		{
			OutActors.Add(PlayerBody);
		}
		else
		{
			UE_VLOG(&Observer, LogPDAISight, Log, TEXT("%s: Head sight blocked by %s"),
				*GetNameSafe(PlayerBody), *GetNameSafe(HitActor));
		}
	}
}

AActor* UPDAITargetSensingComponent::SelectNearestTarget(const APDAICharacterBase& Observer,
	const TArray<AActor*>& Candidates, TFunctionRef<bool(AActor*)> IsHostile, const bool bAllowDownedFallback) const
{
	AActor* BestActive = nullptr;
	AActor* BestDowned = nullptr;
	float ActiveDistance = TNumericLimits<float>::Max();
	float DownedDistance = TNumericLimits<float>::Max();
	for (AActor* Candidate : Candidates)
	{
		const APDCharacterBase* CandidateCharacter = Cast<APDCharacterBase>(Candidate);
		const UPDHealthComponent* CandidateHealth = CandidateCharacter ? CandidateCharacter->GetHealthComponent() : nullptr;
		if (!IsValid(Candidate) || !IsHostile(Candidate) || (CandidateHealth && CandidateHealth->IsDead())) continue;
		const float Distance = FVector::DistSquared(Observer.GetActorLocation(), Candidate->GetActorLocation());
		if (CandidateHealth && !CandidateHealth->IsAlive())
		{
			if (bAllowDownedFallback && Distance < DownedDistance) { BestDowned = Candidate; DownedDistance = Distance; }
		}
		else if (Distance < ActiveDistance)
		{
			BestActive = Candidate;
			ActiveDistance = Distance;
		}
	}
	return BestActive ? BestActive : BestDowned;
}
