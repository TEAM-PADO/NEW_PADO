#include "PADO/Inventory/Loot/PDCorpseLootComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "GameFramework/Character.h"
#include "Net/UnrealNetwork.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "PDCorpseLoot"

UPDCorpseLootComponent::UPDCorpseLootComponent()
{
	// 사망한 플레이어의 소지품이 모두 들어와야 하므로 칸 제한이 없다. 주민 시체는 블루프린트에서 정한다.
	SlotCapacity = 0;
	DisplayName = LOCTEXT("CorpseTitle", "시체");

	// 내용물은 시체가 될 때 굴린다. 살아 있는 몸의 전리품은 미리 만들지 않는다.
	bRollLootAtBeginPlay = false;

	// 시체 뒤지기 소리(2026-12-07 연결). 상자는 이 컴포넌트를 쓰지 않는다.
	static ConstructorHelpers::FObjectFinder<USoundBase> SearchAudio(
		TEXT("/Game/PADO/Audio/Loot/SW_Loot_SearchBody.SW_Loot_SearchBody"));
	SearchSound = SearchAudio.Object;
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
	if (!bCorpse || !HasServerAuthority() || !Commands || !Commands->ServerOpenContainer(this))
	{
		return false;
	}
	// 뒤지기 시작하는 소리. 여러 명이 연달아 열어도 SearchSoundCooldown 안에는 한 번만 낸다.
	const UWorld* World = GetWorld();
	if (SearchSound && World && World->GetTimeSeconds() >= NextSearchSoundTime)
	{
		NextSearchSoundTime = World->GetTimeSeconds() + SearchSoundCooldown;
		MulticastPlaySearchSound(GetAccessLocation());
	}
	return true;
}

void UPDCorpseLootComponent::MulticastPlaySearchSound_Implementation(const FVector_NetQuantize Location)
{
	if (!SearchSound || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (!SearchSoundAttenuation)
	{
		SearchSoundAttenuation = NewObject<USoundAttenuation>(this);
		FSoundAttenuationSettings& Settings = SearchSoundAttenuation->Attenuation;
		Settings.bAttenuate = true;
		Settings.bSpatialize = true;
		Settings.DistanceAlgorithm = EAttenuationDistanceModel::Linear;
		Settings.AttenuationShape = EAttenuationShape::Sphere;
		Settings.AttenuationShapeExtents = FVector(FMath::Max(0.0f, SearchSoundInnerRadius), 0.0f, 0.0f);
		Settings.FalloffDistance = FMath::Max(1.0f, SearchSoundFalloffDistance);
	}
	UGameplayStatics::PlaySoundAtLocation(this, SearchSound, Location, FRotator::ZeroRotator,
		1.0f, 1.0f, 0.0f, SearchSoundAttenuation);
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
