#include "PADO/Item/Animation/PDAnimNotifyState_MagazineSwap.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Item/Trait/PDItemMagazineVisualTrait.h"

namespace PDMagazineSwap
{
	/** 진행 중인 교체다. 같은 캐릭터의 여러 메시가 몽타주를 함께 재생해도 하나만 만든다. */
	struct FActiveSwap
	{
		TWeakObjectPtr<USkeletalMeshComponent> StartedBy;
		TWeakObjectPtr<USkeletalMeshComponent> GunMesh;
		TWeakObjectPtr<UStaticMeshComponent> HandMagazine;
		FName MagazineBone;
	};

	TMap<TWeakObjectPtr<AActor>, FActiveSwap>& ActiveSwaps()
	{
		static TMap<TWeakObjectPtr<AActor>, FActiveSwap> Swaps;
		return Swaps;
	}

	void Restore(FActiveSwap& Swap)
	{
		if (USkeletalMeshComponent* Gun = Swap.GunMesh.Get())
		{
			Gun->UnHideBoneByName(Swap.MagazineBone);
		}
		if (UStaticMeshComponent* Magazine = Swap.HandMagazine.Get())
		{
			Magazine->DestroyComponent();
		}
	}
}

void UPDAnimNotifyState_MagazineSwap::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	AActor* Holder = MeshComp ? MeshComp->GetOwner() : nullptr;
	const UPDHeldItemComponent* Hand = Holder ? Holder->FindComponentByClass<UPDHeldItemComponent>() : nullptr;
	const APDWorldItemActor* Item = Hand ? Hand->GetHeldItem() : nullptr;
	const UPDItemDefinition* Definition = Item ? Item->GetItemDefinition() : nullptr;
	const UPDItemMagazineVisualTrait* Trait = Definition ? Definition->FindTrait<UPDItemMagazineVisualTrait>() : nullptr;
	USkeletalMeshComponent* Gun = Item ? Cast<USkeletalMeshComponent>(Item->GetItemMesh()) : nullptr;
	if (!Trait || !Gun || PDMagazineSwap::ActiveSwaps().Contains(Holder))
	{
		return;
	}

	PDMagazineSwap::FActiveSwap Swap;
	Swap.StartedBy = MeshComp;
	Swap.GunMesh = Gun;
	Swap.MagazineBone = Trait->MagazineBoneName;
	if (Gun->GetBoneIndex(Trait->MagazineBoneName) != INDEX_NONE)
	{
		Gun->HideBoneByName(Trait->MagazineBoneName, PBO_None);
	}
	if (UStaticMesh* MagazineMesh = Trait->HandMagazineMesh.LoadSynchronous())
	{
		UStaticMeshComponent* Magazine = NewObject<UStaticMeshComponent>(Holder, NAME_None, RF_Transient);
		Magazine->SetStaticMesh(MagazineMesh);
		Magazine->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Magazine->SetGenerateOverlapEvents(false);
		Magazine->RegisterComponent();
		Magazine->AttachToComponent(MeshComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Trait->HandSocketName);
		Magazine->SetRelativeTransform(Trait->HandOffset);
		Swap.HandMagazine = Magazine;
	}
	PDMagazineSwap::ActiveSwaps().Add(Holder, Swap);
}

void UPDAnimNotifyState_MagazineSwap::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	AActor* Holder = MeshComp ? MeshComp->GetOwner() : nullptr;
	PDMagazineSwap::FActiveSwap* Swap = PDMagazineSwap::ActiveSwaps().Find(Holder);
	if (!Swap || Swap->StartedBy.Get() != MeshComp)
	{
		return;
	}
	PDMagazineSwap::Restore(*Swap);
	PDMagazineSwap::ActiveSwaps().Remove(Holder);
}

FString UPDAnimNotifyState_MagazineSwap::GetNotifyName_Implementation() const
{
	return TEXT("Magazine Swap");
}
