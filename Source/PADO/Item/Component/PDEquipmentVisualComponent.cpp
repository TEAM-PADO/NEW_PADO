#include "PADO/Item/Component/PDEquipmentVisualComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/Character.h"
#include "Net/UnrealNetwork.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Inventory/Loot/PDLootContainerComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Inventory/PDItemContainer.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Catalog/PDItemCatalogSubsystem.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemEquipmentVisualTrait.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDEquipmentVisual, Log, All);

UPDEquipmentVisualComponent::UPDEquipmentVisualComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UPDEquipmentVisualComponent::BeginPlay()
{
	Super::BeginPlay();

	// 목록이 몸보다 먼저 도착했으면 여기서 붙인다.
	ApplyWornItems();
}

void UPDEquipmentVisualComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UPDLootContainerComponent* Corpse = CorpseContainer.Get())
	{
		Corpse->OnContainerChanged.RemoveDynamic(this, &UPDEquipmentVisualComponent::ServerSyncWithCorpse);
	}
	CorpseContainer.Reset();

	for (FPDSpawnedEquipmentVisual& Visual : SpawnedVisuals)
	{
		DestroyMesh(Visual);
	}
	SpawnedVisuals.Reset();
	Super::EndPlay(EndPlayReason);
}

void UPDEquipmentVisualComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 입은 모습은 모두가 본다. 인벤토리 내용과 달리 소유자 전용이 아니다.
	DOREPLIFETIME(UPDEquipmentVisualComponent, WornItems);
}

UMeshComponent* UPDEquipmentVisualComponent::GetVisualMesh(int32 Slot) const
{
	const FPDSpawnedEquipmentVisual* Visual = SpawnedVisuals.FindByPredicate(
		[Slot](const FPDSpawnedEquipmentVisual& Candidate) { return Candidate.Slot == Slot; });
	return Visual ? Visual->Mesh.Get() : nullptr;
}

void UPDEquipmentVisualComponent::ServerShowEquipment(const FPDItemContainer& Equipment)
{
	if (!HasServerAuthority() || IsFollowingCorpse())
	{
		return;
	}

	TArray<FPDWornEquipmentVisual> NewItems;
	for (const FPDItemContainerEntry& Entry : Equipment.GetEntries())
	{
		// 무기는 손의 액터로 보인다. 손에 들지 않은 장착 무기는 보이지 않는다.
		if (UPDInventoryComponent::IsWeaponSlot(Entry.SlotIndex))
		{
			continue;
		}

		FPDWornEquipmentVisual& Worn = NewItems.AddDefaulted_GetRef();
		Worn.Slot = Entry.SlotIndex;
		Worn.ItemId = Entry.Item.ItemId;
		Worn.InstanceId = Entry.Item.InstanceId;
	}
	NewItems.Sort([](const FPDWornEquipmentVisual& A, const FPDWornEquipmentVisual& B) { return A.Slot < B.Slot; });
	SetWornItems(MoveTemp(NewItems));
}

void UPDEquipmentVisualComponent::ServerFollowCorpse(UPDLootContainerComponent& Corpse)
{
	if (!HasServerAuthority() || IsFollowingCorpse())
	{
		return;
	}

	CorpseContainer = &Corpse;
	Corpse.OnContainerChanged.AddDynamic(this, &UPDEquipmentVisualComponent::ServerSyncWithCorpse);
}

void UPDEquipmentVisualComponent::ServerSyncWithCorpse()
{
	const UPDLootContainerComponent* Corpse = CorpseContainer.Get();
	if (!HasServerAuthority() || !Corpse)
	{
		return;
	}

	// 아이템 ID로 따라가므로 시체 안에서 칸을 옮겨도 그대로 보인다. 다른 장비를 넣어도 입히지 않는다.
	TArray<FPDWornEquipmentVisual> Remaining = WornItems;
	Remaining.RemoveAll([Corpse](const FPDWornEquipmentVisual& Worn)
	{
		return !Corpse->GetContainer().FindByInstanceId(Worn.InstanceId);
	});
	SetWornItems(MoveTemp(Remaining));
}

const UPDItemCatalog* UPDEquipmentVisualComponent::GetCatalog() const
{
	return CatalogOverride ? CatalogOverride.Get() : UPDItemCatalogSubsystem::GetCatalog(this);
}

void UPDEquipmentVisualComponent::OnRep_WornItems()
{
	ApplyWornItems();
}

bool UPDEquipmentVisualComponent::HasServerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority() && GetNetMode() != NM_Client;
}

void UPDEquipmentVisualComponent::SetWornItems(TArray<FPDWornEquipmentVisual>&& NewItems)
{
	if (NewItems == WornItems)
	{
		return;
	}

	WornItems = MoveTemp(NewItems);

	// 서버(리슨 호스트)에는 OnRep이 없으므로 직접 맞춘다.
	ApplyWornItems();
	if (AActor* Owner = GetOwner())
	{
		Owner->ForceNetUpdate();
	}
}

void UPDEquipmentVisualComponent::ApplyWornItems()
{
	// 화면이 없는 서버는 메시를 만들지 않는다.
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}

	// 벗었거나 다른 장비로 바뀐 칸부터 없앤다.
	for (int32 Index = SpawnedVisuals.Num() - 1; Index >= 0; --Index)
	{
		const FPDSpawnedEquipmentVisual& Visual = SpawnedVisuals[Index];
		const bool bStillWorn = WornItems.ContainsByPredicate([&Visual](const FPDWornEquipmentVisual& Worn)
		{
			return Worn.Slot == Visual.Slot && Worn.ItemId == Visual.ItemId;
		});
		if (!bStillWorn)
		{
			DestroyMesh(SpawnedVisuals[Index]);
			SpawnedVisuals.RemoveAt(Index);
		}
	}

	USkeletalMeshComponent* Body = FindBodyMesh();
	if (!Body || !Body->IsRegistered() || !GetCatalog())
	{
		return;
	}

	for (const FPDWornEquipmentVisual& Worn : WornItems)
	{
		const bool bAlreadySpawned = SpawnedVisuals.ContainsByPredicate(
			[&Worn](const FPDSpawnedEquipmentVisual& Visual) { return Visual.Slot == Worn.Slot; });
		if (bAlreadySpawned)
		{
			continue;
		}

		// 외형이 없는 장비는 능력치만 있고 보이지 않는다.
		const UPDItemEquipmentVisualTrait* Trait = FindVisualTrait(Worn.ItemId);
		if (!Trait)
		{
			continue;
		}

		FPDSpawnedEquipmentVisual& Visual = SpawnedVisuals.AddDefaulted_GetRef();
		Visual.Slot = Worn.Slot;
		Visual.ItemId = Worn.ItemId;

		// 이미 메모리에 있으면 바로 붙인다. 없으면 불러온 뒤 다음 틱 이후에 붙는다.
		// 캐릭터마다 체형이 달라, 몸 메시에 맞춘 메시가 따로 있으면 그것을 입는다.
		const FSoftObjectPath MeshPath = Trait->GetMeshPath(Body->GetSkeletalMeshAsset());
		if (MeshPath.ResolveObject())
		{
			CreateMesh(Visual, *Trait, *Body);
		}
		else
		{
			Visual.LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
				TArray<FSoftObjectPath>{ MeshPath },
				FStreamableDelegate::CreateUObject(
					this, &UPDEquipmentVisualComponent::HandleMeshLoaded, Worn.Slot, Worn.ItemId));
		}
	}

	UpdateHiddenBodyComponents();
}

void UPDEquipmentVisualComponent::UpdateHiddenBodyComponents()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	// 메시가 붙은 장비만 가린다. 메시를 불러오는 동안 몸이 비어 보이지 않게 한다.
	TArray<FName> Names;
	for (const FPDSpawnedEquipmentVisual& Visual : SpawnedVisuals)
	{
		const UPDItemEquipmentVisualTrait* Trait = Visual.Mesh ? FindVisualTrait(Visual.ItemId) : nullptr;
		if (Trait)
		{
			Names.Append(Trait->HiddenBodyComponents);
		}
	}

	for (int32 Index = HiddenBodyComponents.Num() - 1; Index >= 0; --Index)
	{
		USceneComponent* Component = HiddenBodyComponents[Index];
		if (!IsValid(Component))
		{
			HiddenBodyComponents.RemoveAt(Index);
		}
		else if (!Names.Contains(Component->GetFName()))
		{
			Component->SetVisibility(true);
			HiddenBodyComponents.RemoveAt(Index);
		}
	}

	if (Names.IsEmpty())
	{
		return;
	}
	Owner->ForEachComponent<USceneComponent>(false, [this, &Names](USceneComponent* Component)
	{
		if (Component->GetVisibleFlag() && Names.Contains(Component->GetFName()))
		{
			Component->SetVisibility(false);
			HiddenBodyComponents.Add(Component);
		}
	});
}

void UPDEquipmentVisualComponent::HandleMeshLoaded(int32 Slot, FGameplayTag ItemId)
{
	// 불러오는 동안 벗었거나 다른 장비로 바뀌었으면 그 항목은 이미 없다.
	FPDSpawnedEquipmentVisual* Visual = SpawnedVisuals.FindByPredicate([Slot, ItemId](const FPDSpawnedEquipmentVisual& Candidate)
	{
		return Candidate.Slot == Slot && Candidate.ItemId == ItemId;
	});
	const UPDItemEquipmentVisualTrait* Trait = FindVisualTrait(ItemId);
	USkeletalMeshComponent* Body = FindBodyMesh();
	if (!Visual || Visual->Mesh || !Trait || !Body)
	{
		return;
	}

	Visual->LoadHandle.Reset();
	CreateMesh(*Visual, *Trait, *Body);
	UpdateHiddenBodyComponents();
}

void UPDEquipmentVisualComponent::CreateMesh(
	FPDSpawnedEquipmentVisual& Visual,
	const UPDItemEquipmentVisualTrait& Trait,
	USkeletalMeshComponent& Body)
{
	AActor* Owner = GetOwner();
	const FSoftObjectPath MeshPath = Trait.GetMeshPath(Body.GetSkeletalMeshAsset());
	UObject* Asset = MeshPath.ResolveObject();
	if (!Owner)
	{
		return;
	}

	UMeshComponent* Mesh = nullptr;
	if (USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(Asset))
	{
		USkeletalMeshComponent* SkeletalComponent = NewObject<USkeletalMeshComponent>(Owner, NAME_None, RF_Transient);
		SkeletalComponent->SetSkeletalMeshAsset(SkeletalMesh);
		// 포즈를 몸에서 받으므로 경계도 몸을 따른다. 래그돌로 몸이 원점에서 멀어져도 잘리지 않는다.
		SkeletalComponent->bUseBoundsFromLeaderPoseComponent = Trait.UsesLeaderPose();
		Mesh = SkeletalComponent;
	}
	else if (UStaticMesh* StaticMesh = Cast<UStaticMesh>(Asset))
	{
		UStaticMeshComponent* StaticComponent = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
		StaticComponent->SetStaticMesh(StaticMesh);
		Mesh = StaticComponent;
	}
	else
	{
		UE_LOG(LogPDEquipmentVisual, Warning, TEXT("'%s': %s의 착용 메시 '%s'를 불러오지 못했습니다."),
			*GetNameSafe(Owner), *Visual.ItemId.ToString(), *MeshPath.ToString());
		return;
	}

	// 보이기만 한다. 총알·이동·카메라·상호작용 판정은 몸이 맡는다.
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->CanCharacterStepUpOn = ECB_No;
	Mesh->RegisterComponent();

	// 의상은 몸과 같은 원점에서 저작되어 있어 몸 원점에 그대로 붙인다.
	const bool bLeaderPose = Trait.UsesLeaderPose();
	Mesh->AttachToComponent(
		&Body,
		FAttachmentTransformRules::SnapToTargetIncludingScale,
		bLeaderPose ? NAME_None : Trait.AttachSocketName);
	if (!bLeaderPose)
	{
		Mesh->SetRelativeTransform(Trait.RelativeTransform);
	}
	else
	{
		CastChecked<USkeletalMeshComponent>(Mesh)->SetLeaderPoseComponent(&Body);
	}

	Visual.Mesh = Mesh;
}

void UPDEquipmentVisualComponent::DestroyMesh(FPDSpawnedEquipmentVisual& Visual)
{
	if (Visual.LoadHandle)
	{
		Visual.LoadHandle->CancelHandle();
		Visual.LoadHandle.Reset();
	}
	if (Visual.Mesh)
	{
		Visual.Mesh->DestroyComponent();
		Visual.Mesh = nullptr;
	}
}

const UPDItemEquipmentVisualTrait* UPDEquipmentVisualComponent::FindVisualTrait(FGameplayTag ItemId) const
{
	const UPDItemCatalog* Catalog = GetCatalog();
	const UPDItemDefinition* Definition = Catalog ? Catalog->FindDefinition(ItemId) : nullptr;
	return Definition ? Definition->FindTrait<UPDItemEquipmentVisualTrait>() : nullptr;
}

USkeletalMeshComponent* UPDEquipmentVisualComponent::FindBodyMesh() const
{
	AActor* Owner = GetOwner();
	if (const APDCharacterBase* Character = Cast<APDCharacterBase>(Owner))
	{
		// 래그돌 메시는 애니메이션 원본과 따로 보이는 몸이다. 지정하지 않았으면 캐릭터 메시다.
		const UPDHealthComponent* Health = Character->GetHealthComponent();
		if (USkeletalMeshComponent* VisibleBody = Health ? Health->GetRagdollMesh() : nullptr)
		{
			return VisibleBody;
		}
		return Character->GetMesh();
	}
	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		return Character->GetMesh();
	}
	return Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
}
