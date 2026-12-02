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

namespace
{
	/** 지금 든 총의 판정 규칙(없으면 기본값)과 총구를 찾는 데 쓰는 것. */
	struct FShotSource
	{
		const UPDAbilitySourceComponent* WeaponSource = nullptr;
		const APDWorldItemActor* Weapon = nullptr;
		const UPDAimLineTraceTargeting* Trace = nullptr;
		ECollisionChannel Channel = PDCollisionChannel::Weapon;
	};

	FShotSource ResolveShotSource(const APawn& Shooter)
	{
		FShotSource Source;
		const UPDHeldItemComponent* HeldItems = Shooter.FindComponentByClass<UPDHeldItemComponent>();
		Source.Weapon = HeldItems ? HeldItems->GetHeldItem() : nullptr;
		Source.WeaponSource = Source.Weapon ? Source.Weapon->GetAbilitySourceComponent() : nullptr;
		const UPDFireActionDefinition* Fire = Source.WeaponSource
			? Cast<UPDFireActionDefinition>(Source.WeaponSource->GetActionDefinition()) : nullptr;
		Source.Trace = Fire ? Cast<UPDAimLineTraceTargeting>(Fire->ActionTargeting) : nullptr;
		if (Source.Trace) Source.Channel = UEngineTypes::ConvertToCollisionChannel(Source.Trace->ShotTraceChannel.GetValue());
		return Source;
	}

	/** 총구 소켓에서 쏘는 총이면 총구 위치. 조준점이 총구보다 뒤(표적에 바짝 붙음)면 총은 시점에서 쏘므로 false다. */
	bool ResolveMuzzle(const APawn& Shooter, const FShotSource& Source, const FVector& AimPoint, const FVector& Direction, FVector& OutMuzzle)
	{
		if (!Source.Trace || !Source.Weapon) return false;
		EPDAimTraceOrigin OriginMode = Source.Trace->TraceOrigin;
		if (const IPDAimStateProvider* Aim = Cast<IPDAimStateProvider>(&Shooter))
		{
			if (const EPDAimTraceOrigin* Override = Source.Trace->OriginByAimState.Find(Aim->GetAimState())) OriginMode = *Override;
		}
		const UMeshComponent* ItemMesh = Source.Weapon->GetItemMesh();
		if (OriginMode != EPDAimTraceOrigin::ItemSocket || !ItemMesh || !ItemMesh->DoesSocketExist(Source.Trace->ItemSocketName)) return false;
		OutMuzzle = ItemMesh->GetSocketLocation(Source.Trace->ItemSocketName);
		return FVector::DotProduct(AimPoint - OutMuzzle, Direction) > 0.0f;
	}
}

void PDAIShotReconstruction::RebuildShot(APawn& Shooter, FVector& OutStart, FVector& OutImpact, float& OutSpreadTan)
{
	// 조준점은 시점에서 잡고, 총구 소켓에서 쏘는 총이면 총구에서 다시 쏜다(UPDAimLineTraceTargeting과 같은 순서).
	FVector Origin;
	FRotator Direction;
	PDViewPoint::GetActorViewPoint(Shooter, Origin, Direction);
	const FShotSource Source = ResolveShotSource(Shooter);
	const UPDAimLineTraceTargeting* Trace = Source.Trace;
	const float ShotDistance = Trace ? Trace->TraceDistance : PDZombieHearingRules::ShotTraceDistance;
	const ECollisionChannel ChannelToTrace = Source.Channel;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(PDAIShotReconstruction), true);
	PDTargetingCollision::AddIgnoredSourceActors(Query, Shooter, Source.WeaponSource);
	UWorld* World = Shooter.GetWorld();
	FHitResult Hit;
	const FVector ViewEnd = Origin + Direction.Vector() * ShotDistance;
	OutImpact = World && World->LineTraceSingleByChannel(Hit, Origin, ViewEnd, ChannelToTrace, Query) ? Hit.ImpactPoint : ViewEnd;
	OutStart = Origin;
	FVector Muzzle;
	if (World && ResolveMuzzle(Shooter, Source, OutImpact, Direction.Vector(), Muzzle))
	{
		OutStart = Muzzle;
		FHitResult MuzzleHit;
		if (World->LineTraceSingleByChannel(MuzzleHit, Muzzle, OutImpact + (OutImpact - Muzzle).GetSafeNormal() * 10.0f,
			ChannelToTrace, Query)) OutImpact = MuzzleHit.ImpactPoint;
	}
	// 퍼짐(산탄, 지향사격, 이동 중)은 탄을 중심선에서 벗어나게 한다. 거리에 따라 근접 판정 범위를 넓힌다.
	OutSpreadTan = Trace ? FMath::Tan(FMath::DegreesToRadians(Trace->GetSpreadHalfAngleDegrees(&Shooter))) : 0.0f;
}

bool PDAIShotReconstruction::CanShotReach(APawn& Shooter, const AActor& Target, const FVector& AimPoint)
{
	FVector Start;
	FRotator ViewRotation;
	PDViewPoint::GetActorViewPoint(Shooter, Start, ViewRotation);
	const FVector Direction = (AimPoint - Start).GetSafeNormal();
	FVector Muzzle;
	if (ResolveMuzzle(Shooter, ResolveShotSource(Shooter), AimPoint, Direction, Muzzle)) Start = Muzzle;
	return IsShotPathClear(Shooter, Target, Start, AimPoint);
}

bool PDAIShotReconstruction::IsShotPathClear(APawn& Shooter, const AActor& Target, const FVector& Start, const FVector& AimPoint)
{
	UWorld* World = Shooter.GetWorld();
	if (!World) return false;
	const FShotSource Source = ResolveShotSource(Shooter);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(PDAIShotPathClear), true);
	PDTargetingCollision::AddIgnoredSourceActors(Query, Shooter, Source.WeaponSource);
	// 총알 판정(2단계)처럼 끝점 너머로 조금 더 본다. 끝점이 몸 표면에 딱 닿을 때 오차로 놓치지 않게 한다.
	const FVector End = AimPoint + (AimPoint - Start).GetSafeNormal() * 10.0f;
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, Start, End, Source.Channel, Query)) return true;
	const AActor* HitActor = Hit.GetActor();
	return HitActor == &Target || (HitActor && HitActor->IsOwnedBy(&Target));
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
