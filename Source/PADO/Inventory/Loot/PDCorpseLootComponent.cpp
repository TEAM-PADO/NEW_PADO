#include "PADO/Inventory/Loot/PDCorpseLootComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "GameFramework/Character.h"
#include "Net/UnrealNetwork.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"

#define LOCTEXT_NAMESPACE "PDCorpseLoot"

UPDCorpseLootComponent::UPDCorpseLootComponent()
{
	// 사망한 플레이어의 소지품이 모두 들어와야 하므로 칸 제한이 없다. 주민 시체는 블루프린트에서 정한다.
	SlotCapacity = 0;
	DisplayName = LOCTEXT("CorpseTitle", "시체");

	// 내용물은 시체가 될 때 굴린다. 살아 있는 몸의 전리품은 미리 만들지 않는다.
	bRollLootAtBeginPlay = false;
}

void UPDCorpseLootComponent::BeginPlay()
{
	Super::BeginPlay();

	if (bStartAsCorpse)
	{
		ServerBecomeCorpse();
	}
}

void UPDCorpseLootComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (InteractionVolume)
	{
		InteractionVolume->DestroyComponent();
		InteractionVolume = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void UPDCorpseLootComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UPDCorpseLootComponent, bCorpse);
}

bool UPDCorpseLootComponent::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	return bCorpse && bLootable && Context.Instigator && Context.Instigator->IsAlive() &&
		UPDInventoryCommandComponent::FindForPawn(Context.Instigator) != nullptr;
}

bool UPDCorpseLootComponent::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	UPDInventoryCommandComponent* Commands = Context.Instigator
		? UPDInventoryCommandComponent::FindForPawn(Context.Instigator)
		: nullptr;
	return bCorpse && HasServerAuthority() && Commands && Commands->ServerOpenContainer(this);
}

FVector UPDCorpseLootComponent::GetAccessLocation() const
{
	return InteractionVolume ? InteractionVolume->GetComponentLocation() : Super::GetAccessLocation();
}

bool UPDCorpseLootComponent::ServerBecomeCorpse()
{
	AActor* Owner = GetOwner();
	if (!Owner || !HasServerAuthority() || bCorpse)
	{
		return false;
	}

	bCorpse = true;
	if (LootTable)
	{
		FRandomStream Random(FMath::Rand());
		ServerRollLoot(Random);
	}
	EnsureInteractionVolume();
	Owner->ForceNetUpdate();
	return true;
}

void UPDCorpseLootComponent::OnRep_Corpse()
{
	if (bCorpse)
	{
		EnsureInteractionVolume();
	}
}

USceneComponent* UPDCorpseLootComponent::FindBodyMesh() const
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return nullptr;
	}

	if (const APDCharacterBase* Character = Cast<APDCharacterBase>(Owner))
	{
		if (const UPDHealthComponent* Health = Character->GetHealthComponent())
		{
			if (USkeletalMeshComponent* Mesh = Health->GetRagdollMesh())
			{
				return Mesh;
			}
		}
	}

	if (const ACharacter* Character = Cast<ACharacter>(Owner); Character && Character->GetMesh())
	{
		return Character->GetMesh();
	}

	if (USkeletalMeshComponent* Mesh = Owner->FindComponentByClass<USkeletalMeshComponent>())
	{
		return Mesh;
	}
	return Owner->GetRootComponent();
}

void UPDCorpseLootComponent::EnsureInteractionVolume()
{
	AActor* Owner = GetOwner();
	USceneComponent* BodyMesh = FindBodyMesh();
	if (InteractionVolume || !Owner || !BodyMesh)
	{
		return;
	}

	// 상호작용 탐색(Visibility)에만 겹친다. 막지 않으므로 다른 Visibility 판정에도 영향이 없다.
	USphereComponent* Sphere = NewObject<USphereComponent>(Owner, TEXT("CorpseInteraction"), RF_Transient);
	Sphere->InitSphereRadius(InteractionRadius);
	Sphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Sphere->SetCollisionObjectType(ECC_WorldDynamic);
	Sphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	Sphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Overlap);
	Sphere->SetGenerateOverlapEvents(false);
	Sphere->SetCanEverAffectNavigation(false);
	Sphere->SetHiddenInGame(true);
	Sphere->RegisterComponent();

	// 래그돌은 머신마다 따로 구르므로 뼈를 따라가야 그 머신 화면의 시체 위치와 맞는다.
	const FName Bone = BodyMesh->DoesSocketExist(InteractionBoneName) ? InteractionBoneName : NAME_None;
	Sphere->AttachToComponent(BodyMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Bone);
	InteractionVolume = Sphere;
}

#undef LOCTEXT_NAMESPACE
