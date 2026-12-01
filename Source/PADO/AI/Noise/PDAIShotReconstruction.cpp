#include "PDAIShotReconstruction.h"

#include "PADO/AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Interface/PDAimStateProvider.h"
#include "PADO/AbilitySystem/Targeting/PDAimLineTraceTargeting.h"
#include "PADO/AbilitySystem/Targeting/PDTargetingCollision.h"
#include "PADO/AI/Zombie/Hearing/PDZombieHearingSubsystem.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Core/PDViewPoint.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "Components/MeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

void PDAIShotReconstruction::RebuildShot(APawn& Shooter, FVector& OutStart, FVector& OutImpact, float& OutSpreadTan)
{
	// 조준점은 시점에서 잡고, 총구 소켓에서 쏘는 총이면 총구에서 다시 쏜다(UPDAimLineTraceTargeting과 같은 순서).
	FVector Origin;
	FRotator Direction;
	PDViewPoint::GetActorViewPoint(Shooter, Origin, Direction);
	const UPDHeldItemComponent* HeldItems = Shooter.FindComponentByClass<UPDHeldItemComponent>();
	const APDWorldItemActor* Weapon = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDAbilitySourceComponent* WeaponSource = Weapon ? Weapon->GetAbilitySourceComponent() : nullptr;
	const UPDFireActionDefinition* Fire = WeaponSource ? Cast<UPDFireActionDefinition>(WeaponSource->GetActionDefinition()) : nullptr;
	const UPDAimLineTraceTargeting* Trace = Fire ? Cast<UPDAimLineTraceTargeting>(Fire->ActionTargeting) : nullptr;
	const float ShotDistance = Trace ? Trace->TraceDistance : PDZombieHearingRules::ShotTraceDistance;
	const ECollisionChannel ChannelToTrace = Trace ? UEngineTypes::ConvertToCollisionChannel(Trace->ShotTraceChannel.GetValue()) :
		PDCollisionChannel::Weapon;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(PDAIShotReconstruction), true);
	PDTargetingCollision::AddIgnoredSourceActors(Query, Shooter, WeaponSource);
	UWorld* World = Shooter.GetWorld();
	FHitResult Hit;
	const FVector ViewEnd = Origin + Direction.Vector() * ShotDistance;
	OutImpact = World && World->LineTraceSingleByChannel(Hit, Origin, ViewEnd, ChannelToTrace, Query) ? Hit.ImpactPoint : ViewEnd;
	OutStart = Origin;
	if (World && Trace && Weapon)
	{
		EPDAimTraceOrigin OriginMode = Trace->TraceOrigin;
		if (const IPDAimStateProvider* Aim = Cast<IPDAimStateProvider>(&Shooter))
		{
			if (const EPDAimTraceOrigin* Override = Trace->OriginByAimState.Find(Aim->GetAimState())) OriginMode = *Override;
		}
		const UMeshComponent* ItemMesh = Weapon->GetItemMesh();
		if (OriginMode == EPDAimTraceOrigin::ItemSocket && ItemMesh && ItemMesh->DoesSocketExist(Trace->ItemSocketName))
		{
			const FVector Muzzle = ItemMesh->GetSocketLocation(Trace->ItemSocketName);
			// 표적에 바짝 붙으면 총구가 조준점보다 앞이다. 그때 총은 시점에서 쏜다.
			if (FVector::DotProduct(OutImpact - Muzzle, Direction.Vector()) > 0.0f)
			{
				OutStart = Muzzle;
				FHitResult MuzzleHit;
				if (World->LineTraceSingleByChannel(MuzzleHit, Muzzle, OutImpact + (OutImpact - Muzzle).GetSafeNormal() * 10.0f,
					ChannelToTrace, Query)) OutImpact = MuzzleHit.ImpactPoint;
			}
		}
	}
	// 퍼짐(산탄, 지향사격, 이동 중)은 탄을 중심선에서 벗어나게 한다. 거리에 따라 근접 판정 범위를 넓힌다.
	OutSpreadTan = Trace ? FMath::Tan(FMath::DegreesToRadians(Trace->GetSpreadHalfAngleDegrees(&Shooter))) : 0.0f;
}

bool PDAIShotReconstruction::IsNearShot(const FVector& Location, const FVector& ShotStart, const FVector& Impact,
	const float Range, const float SpreadTan)
{
	const FVector Closest = FMath::ClosestPointOnSegment(Location, ShotStart, Impact);
	const float Along = FVector::Dist(ShotStart, Closest);
	const float ShotLength = FVector::Dist(ShotStart, Impact);
	return FVector::Dist(Location, Closest) <= Range + Along * SpreadTan
		|| FVector::Dist(Location, Impact) <= Range + ShotLength * SpreadTan;
}
