#include "PADO/Item/Component/PDHeldItemComponent.h"

#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Targeting/PDAimLineTraceTargeting.h"
#include "PADO/AbilitySystem/Targeting/PDTargetingCollision.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Settings/PDWeaponClearanceSettings.h"

bool UPDHeldItemComponent::IsFireObstructed()
{
	APDWorldItemActor* Item = GetHeldItem();
	if (ObstructionItem.Get() != Item)
	{
		ObstructionItem = Item;
		bFireObstructed = false;
	}
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const UPDItemDefinition* Definition = Item ? Item->GetItemDefinition() : nullptr;
	const UPDFireActionDefinition* Fire = Definition ? Cast<UPDFireActionDefinition>(Definition->UseAction) : nullptr;
	const UPDAimLineTraceTargeting* Trace = Fire ? Cast<UPDAimLineTraceTargeting>(Fire->ActionTargeting) : nullptr;
	const UMeshComponent* Mesh = Item ? Item->GetItemMesh() : nullptr;
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	UWorld* World = GetWorld();
	if (!Character || !Capsule || !Mesh || !Trace || !World)
	{
		bFireObstructed = false;
		return false;
	}

	// The length belongs to the weapon asset, not to a second per-weapon setting. Socket
	// distance is invariant when the carry animation turns the gun across the body.
	const FVector Grip = Mesh->DoesSocketExist(Definition->Presentation.GripSocketName)
		? Mesh->GetSocketTransform(Definition->Presentation.GripSocketName, RTS_Component).GetLocation()
		: FVector::ZeroVector;
	float BarrelLength;
	if (Mesh->DoesSocketExist(Trace->ItemSocketName))
	{
		BarrelLength = FVector::Distance(Grip,
			Mesh->GetSocketTransform(Trace->ItemSocketName, RTS_Component).GetLocation());
	}
	else
	{
		// Some existing guns have no Muzzle socket. Their mesh still supplies the reach.
		const FBoxSphereBounds Bounds = Mesh->CalcBounds(FTransform::Identity);
		BarrelLength = ((Bounds.Origin - Grip).GetAbs() + Bounds.BoxExtent).GetMax();
	}
	BarrelLength *= Mesh->GetComponentScale().GetAbsMax();

	// Read the common settings at each query so tuning applies to every held gun,
	// including guns already lowered by a previous query. No per-item override exists.
	const UPDWeaponClearanceSettings* Settings = GetDefault<UPDWeaponClearanceSettings>();
	const float Radius = FMath::Max(Settings->WeaponClearanceRadius, 0.1f);
	const float BodyRadius = Capsule->GetScaledCapsuleRadius();
	const FVector Up = Character->GetActorUpVector();
	// Stay inside the capsule at shoulder height, including when crouched. Camera and
	// animated hand positions can already be on the far side of a thin wall.
	const float ShoulderHeight = FMath::Clamp(Character->BaseEyeHeight - BodyRadius * 0.5f,
		0.0f, FMath::Max(0.0f, Capsule->GetScaledCapsuleHalfHeight() - Radius));
	const FVector Start = Character->GetActorLocation() + Up * ShoulderHeight;
	const FRotator AimRotation = Character->GetBaseAimRotation();
	const float Reach = BodyRadius + BarrelLength + FMath::Max(0.0f, Settings->WeaponClearanceMargin)
		+ (bFireObstructed ? FMath::Max(0.0f, Settings->WeaponClearanceHysteresis) : 0.0f);
	const FVector End = Start + AimRotation.Vector() * Reach;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDWeaponClearance), true);
	Params.bFindInitialOverlaps = true;
	PDTargetingCollision::AddIgnoredSourceActors(Params, *Character, Item);
	// Bodies remain valid point-blank targets. Only non-target objects which block the
	// weapon channel lower the gun; an interaction overlap is not a wall.
	FCollisionObjectQueryParams Objects(FCollisionObjectQueryParams::AllObjects);
	for (const TEnumAsByte<EObjectTypeQuery> ObjectType : Trace->TargetObjectTypes)
	{
		Objects.RemoveObjectTypesToQuery(UEngineTypes::ConvertToCollisionChannel(ObjectType.GetValue()));
	}
	const ECollisionChannel Channel = UEngineTypes::ConvertToCollisionChannel(Trace->ShotTraceChannel.GetValue());
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, Start, End, FQuat::Identity, Objects,
		FCollisionShape::MakeSphere(Radius), Params);
	bFireObstructed = Hits.ContainsByPredicate([Channel](const FHitResult& Hit)
	{
		return PDTargetingCollision::BlocksChannel(Hit, Channel);
	});
	return bFireObstructed;
}
