#include "PADO/Item/Animation/PDAnimNotifyState_TossHeldItem.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/PDWorldItemActor.h"

namespace PDTossHeldItem
{
	/** 진행 중인 던지기다. 같은 캐릭터의 여러 메시가 몽타주를 함께 재생해도 하나만 만든다. */
	struct FActiveToss
	{
		TWeakObjectPtr<USkeletalMeshComponent> StartedBy;
		TWeakObjectPtr<UStaticMeshComponent> HiddenMesh;
	};

	TMap<TWeakObjectPtr<AActor>, FActiveToss>& ActiveTosses()
	{
		static TMap<TWeakObjectPtr<AActor>, FActiveToss> Tosses;
		return Tosses;
	}
}

void UPDAnimNotifyState_TossHeldItem::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	AActor* Holder = MeshComp ? MeshComp->GetOwner() : nullptr;
	UWorld* World = Holder ? Holder->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld() || World->GetNetMode() == NM_DedicatedServer ||
		PDTossHeldItem::ActiveTosses().Contains(Holder))
	{
		return;
	}
	const UPDHeldItemComponent* Hand = Holder->FindComponentByClass<UPDHeldItemComponent>();
	const APDWorldItemActor* Item = Hand ? Hand->GetHeldItem() : nullptr;
	UStaticMeshComponent* HeldMesh = Item ? Cast<UStaticMeshComponent>(Item->GetItemMesh()) : nullptr;
	UStaticMesh* Mesh = HeldMesh ? HeldMesh->GetStaticMesh() : nullptr;
	if (!Mesh || !HeldMesh->IsVisible())
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStaticMeshActor* Tossed = World->SpawnActor<AStaticMeshActor>(
		AStaticMeshActor::StaticClass(), HeldMesh->GetComponentTransform(), Params);
	if (Tossed)
	{
		Tossed->SetReplicates(false);
		Tossed->SetLifeSpan(LifeSpan);
		UStaticMeshComponent* Body = Tossed->GetStaticMeshComponent();
		Body->SetMobility(EComponentMobility::Movable);
		Body->SetStaticMesh(Mesh);
		for (int32 Index = 0; Index < HeldMesh->GetNumMaterials(); ++Index)
		{
			Body->SetMaterial(Index, HeldMesh->GetMaterial(Index));
		}
		Body->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
		// 던진 사람이나 다른 캐릭터를 밀지 않는다. 바닥과 벽에만 부딪힌다.
		Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		Body->SetGenerateOverlapEvents(false);
		Body->SetSimulatePhysics(true);
		const FVector Velocity = Holder->GetActorTransform().TransformVectorNoScale(LocalVelocity) +
			Holder->GetVelocity();
		Body->SetPhysicsLinearVelocity(Velocity);
		Body->SetPhysicsAngularVelocityInDegrees(
			Holder->GetActorForwardVector() * SpinDegreesPerSecond);
	}

	HeldMesh->SetVisibility(false, true);
	PDTossHeldItem::FActiveToss Toss;
	Toss.StartedBy = MeshComp;
	Toss.HiddenMesh = HeldMesh;
	PDTossHeldItem::ActiveTosses().Add(Holder, Toss);
}

void UPDAnimNotifyState_TossHeldItem::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	AActor* Holder = MeshComp ? MeshComp->GetOwner() : nullptr;
	PDTossHeldItem::FActiveToss* Toss = PDTossHeldItem::ActiveTosses().Find(Holder);
	if (!Toss || Toss->StartedBy.Get() != MeshComp)
	{
		return;
	}
	if (UStaticMeshComponent* HeldMesh = Toss->HiddenMesh.Get())
	{
		HeldMesh->SetVisibility(true, true);
	}
	PDTossHeldItem::ActiveTosses().Remove(Holder);
}

FString UPDAnimNotifyState_TossHeldItem::GetNotifyName_Implementation() const
{
	return TEXT("Toss Held Item");
}
