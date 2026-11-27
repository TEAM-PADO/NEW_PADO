#include "PDRaiderAwarenessSubsystem.h"

#include "PDRaiderStatsComponent.h"
#include "PDRaiderStatsData.h"
#include "PADO/AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Interface/PDAimStateProvider.h"
#include "PADO/AbilitySystem/Targeting/PDAimLineTraceTargeting.h"
#include "PADO/AbilitySystem/Targeting/PDTargetingCollision.h"
#include "PADO/AI/Noise/PDNoiseMessage.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AI/Zombie/Hearing/PDZombieHearingSubsystem.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Core/PDViewPoint.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "Components/MeshComponent.h"
#include "EngineUtils.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDRaiderAwareness, Log, All);

void UPDRaiderAwarenessSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_Client || !UGameplayMessageSubsystem::HasInstance(&InWorld)) return;
	NoiseListener = UGameplayMessageSubsystem::Get(&InWorld).RegisterListener(
		TAG_PD_Message_AI_Noise, this, &ThisClass::HandleNoiseMessage);
}

void UPDRaiderAwarenessSubsystem::Deinitialize()
{
	if (NoiseListener.IsValid()) NoiseListener.Unregister();
	Super::Deinitialize();
}

int32 UPDRaiderAwarenessSubsystem::ReceiveShot(APawn& Shooter, const FVector& ShotStart, const FVector& Impact, const float SpreadTan)
{
	int32 Alerted = 0;
	for (TActorIterator<APDRangedEnemy> It(GetWorld()); It; ++It)
	{
		APDRangedEnemy* Raider = *It;
		UPDRaiderStatsComponent* Stats = Raider->FindComponentByClass<UPDRaiderStatsComponent>();
		const UPDRaiderStatsData* Data = UPDRaiderStatsComponent::FindStats(Raider);
		if (!Stats || !Data || !Raider->IsAlive() || Data->ShotAwarenessRadius <= 0.0f ||
			!UPDRaiderStatsComponent::IsNearShot(Raider->GetActorLocation(), ShotStart, Impact, Data->ShotAwarenessRadius, SpreadTan)) continue;
		UE_LOG(LogPDRaiderAwareness, Verbose, TEXT("%s noticed a shot by %s"), *GetNameSafe(Raider), *GetNameSafe(&Shooter));
		Stats->NotifyShooter(&Shooter);
		++Alerted;
	}
	UE_LOG(LogPDRaiderAwareness, Verbose, TEXT("Shot by %s from %s to %s alerted %d raiders"), *GetNameSafe(&Shooter), *ShotStart.ToCompactString(), *Impact.ToCompactString(), Alerted);
	return Alerted;
}

void UPDRaiderAwarenessSubsystem::HandleNoiseMessage(FGameplayTag Channel, const FPDNoiseMessage& Message)
{
	static const FName GunshotTag(TEXT("Gunshot"));
	APawn* Shooter = Cast<APawn>(Message.Instigator);
	if (Message.NoiseTag != GunshotTag || !Shooter || !Shooter->IsPlayerControlled()) return;

	// Rebuild the shot from the shooter's view following the gun rules (UPDAimLineTraceTargeting): aim point from the
	// view, then from the muzzle when the gun fires from its socket, so a wall right in front of the muzzle stops it.
	FVector Origin;
	FRotator Direction;
	PDViewPoint::GetActorViewPoint(*Shooter, Origin, Direction);
	const UPDHeldItemComponent* HeldItems = Shooter->FindComponentByClass<UPDHeldItemComponent>();
	const APDWorldItemActor* Weapon = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDAbilitySourceComponent* WeaponSource = Weapon ? Weapon->GetAbilitySourceComponent() : nullptr;
	const UPDFireActionDefinition* Fire = WeaponSource ? Cast<UPDFireActionDefinition>(WeaponSource->GetActionDefinition()) : nullptr;
	const UPDAimLineTraceTargeting* Trace = Fire ? Cast<UPDAimLineTraceTargeting>(Fire->ActionTargeting) : nullptr;
	const float ShotDistance = Trace ? Trace->TraceDistance : PDZombieHearingRules::ShotTraceDistance;
	const ECollisionChannel ChannelToTrace = Trace ? UEngineTypes::ConvertToCollisionChannel(Trace->ShotTraceChannel.GetValue()) :
		PDCollisionChannel::Weapon;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(PDRaiderShotAwareness), true);
	PDTargetingCollision::AddIgnoredSourceActors(Query, *Shooter, WeaponSource);
	FHitResult Hit;
	const FVector ViewEnd = Origin + Direction.Vector() * ShotDistance;
	FVector Impact = GetWorld()->LineTraceSingleByChannel(Hit, Origin, ViewEnd, ChannelToTrace, Query) ? Hit.ImpactPoint : ViewEnd;
	FVector ShotStart = Origin;
	if (Trace && Weapon)
	{
		EPDAimTraceOrigin OriginMode = Trace->TraceOrigin;
		if (const IPDAimStateProvider* Aim = Cast<IPDAimStateProvider>(Shooter))
		{
			if (const EPDAimTraceOrigin* Override = Trace->OriginByAimState.Find(Aim->GetAimState())) OriginMode = *Override;
		}
		const UMeshComponent* ItemMesh = Weapon->GetItemMesh();
		if (OriginMode == EPDAimTraceOrigin::ItemSocket && ItemMesh && ItemMesh->DoesSocketExist(Trace->ItemSocketName))
		{
			const FVector Muzzle = ItemMesh->GetSocketLocation(Trace->ItemSocketName);
			// Pressed against the target the muzzle is past the aim point; the gun then fires from the view too.
			if (FVector::DotProduct(Impact - Muzzle, Direction.Vector()) > 0.0f)
			{
				ShotStart = Muzzle;
				FHitResult MuzzleHit;
				if (GetWorld()->LineTraceSingleByChannel(MuzzleHit, Muzzle, Impact + (Impact - Muzzle).GetSafeNormal() * 10.0f,
					ChannelToTrace, Query)) Impact = MuzzleHit.ImpactPoint;
			}
		}
	}
	// Spread (shotgun pellets, hip fire, moving) lands shots off the center line: widen the near range with distance.
	const float SpreadTan = Trace ? FMath::Tan(FMath::DegreesToRadians(Trace->GetSpreadHalfAngleDegrees(Shooter))) : 0.0f;
	ReceiveShot(*Shooter, ShotStart, Impact, SpreadTan);
}
