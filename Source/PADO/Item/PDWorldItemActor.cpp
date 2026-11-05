#include "PADO/Item/PDWorldItemActor.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "Components/MeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Math/RotationMatrix.h"
#include "Misc/DataValidation.h"
#include "Net/UnrealNetwork.h"
#include "PADO/AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Inventory/PDItemExchangePolicy.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDWorldItem, Log, All);

namespace PDWorldItem
{
	constexpr float GroundTraceUp = 50.0f;
	constexpr float GroundTraceDown = 10000.0f;
	constexpr float GroundClearance = 1.0f;

	/** 메시 원점·회전·스케일과 무관하게 지면 쪽으로 가장 낮은 모서리를 구한다. */
	double GetMeshBottomOffset(const UMeshComponent& Mesh, const FVector& Origin, const FVector& Up)
	{
		const FBoxSphereBounds LocalBounds = Mesh.CalcBounds(FTransform::Identity);
		const FTransform MeshTransform = Mesh.GetComponentTransform();
		double Bottom = TNumericLimits<double>::Max();
		for (int32 Corner = 0; Corner < 8; ++Corner)
		{
			const FVector LocalCorner = LocalBounds.Origin + LocalBounds.BoxExtent * FVector(
				(Corner & 1) ? 1.0 : -1.0,
				(Corner & 2) ? 1.0 : -1.0,
				(Corner & 4) ? 1.0 : -1.0);
			Bottom = FMath::Min(Bottom, FVector::DotProduct(
				MeshTransform.TransformPosition(LocalCorner) - Origin, Up));
		}
		return Bottom;
	}
}

APDWorldItemActor::APDWorldItemActor()
{
	bReplicates = true;
	SetReplicateMovement(true);

	ItemCollision = CreateDefaultSubobject<USphereComponent>(TEXT("ItemCollision"));
	SetRootComponent(ItemCollision);
	ItemCollision->InitSphereRadius(20.0f);
	ItemCollision->SetCollisionObjectType(ECC_WorldDynamic);
	ItemCollision->SetCollisionResponseToAllChannels(ECR_Ignore);
	ItemCollision->SetCollisionResponseToChannel(ECC_Visibility, ECR_Overlap);
	ItemCollision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ItemCollision->SetGenerateOverlapEvents(false);
	ItemCollision->SetEnableGravity(false);
	ItemCollision->SetSimulatePhysics(false);

	StaticItemMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StaticItemMesh"));
	StaticItemMesh->SetupAttachment(ItemCollision);
	StaticItemMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	SkeletalItemMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("SkeletalItemMesh"));
	SkeletalItemMesh->SetupAttachment(ItemCollision);
	SkeletalItemMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	AbilitySourceComponent =
		CreateDefaultSubobject<UPDAbilitySourceComponent>(TEXT("AbilitySource"));
	MagazineComponent =
		CreateDefaultSubobject<UPDWeaponMagazineComponent>(TEXT("ItemMagazine"));
}

void APDWorldItemActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshDefinition();
	ApplyStatePresentation();
}

#if WITH_EDITOR
EDataValidationResult APDWorldItemActor::IsDataValid(
	FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	// Definition이 비어 있는 상태는 막지 않는다. Blueprint 템플릿과 저작 중인
	// 인스턴스가 여기에 해당하고, 비어 있으면 CanBePickedUp()이 거부하므로
	// 게임 동작에 문제가 생기지 않는다. 지정된 Definition이 실제로 쓸 수
	// 없을 때만 오류로 처리한다.
	FString Error;
	if (ItemDefinition && !ItemDefinition->Validate(Error))
	{
		Context.AddError(FText::FromString(Error));
		return EDataValidationResult::Invalid;
	}

	return Result == EDataValidationResult::NotValidated
		? EDataValidationResult::Valid
		: Result;
}
#endif

void APDWorldItemActor::BeginPlay()
{
	Super::BeginPlay();
	FString Error;
	if (!RefreshDefinition(&Error))
	{
		UE_LOG(
			LogPDWorldItem,
			Error,
			TEXT("Item '%s'의 Definition이 유효하지 않습니다: %s"),
			*GetName(),
			*Error);
	}
	if (HasAuthority() && MagazineComponent && bDefinitionValid)
	{
		MagazineComponent->InitializeMagazine(false);
	}
	if (HasAuthority() && bDefinitionValid)
	{
		EnsureItemInstance();
		RecordLoadedAmmo();
	}
	ApplyStatePresentation();
	PlaceOnGround();
}

void APDWorldItemActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 들린 채로 파괴되면 Holder의 참조와 Ability를 여기서 정리한다.
	// 이게 없으면 HeldItem이 무효 포인터로 남아 OnHeldItemChanged가 울리지 않는다.
	if (HasAuthority() && RuntimeState.State == EPDWorldItemState::Held &&
		IsValid(RuntimeState.Holder))
	{
		if (UPDHeldItemComponent* HolderItems =
			RuntimeState.Holder->FindComponentByClass<UPDHeldItemComponent>())
		{
			HolderItems->ClearHeldItemForDestruction(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

bool APDWorldItemActor::InitializeItem(UPDItemDefinition* NewDefinition)
{
	if (!HasAuthority() || RuntimeState.State != EPDWorldItemState::World ||
		!IsValid(NewDefinition))
	{
		return false;
	}

	UPDItemDefinition* PreviousDefinition = ItemDefinition;
	ItemDefinition = NewDefinition;
	FString Error;
	if (!RefreshDefinition(&Error))
	{
		ItemDefinition = PreviousDefinition;
		RefreshDefinition();
		return false;
	}

	if (!MagazineComponent || !MagazineComponent->InitializeMagazine(true))
	{
		ItemDefinition = PreviousDefinition;
		RefreshDefinition();
		return false;
	}

	// 새 Definition의 새 아이템이다. 이전 종류의 ID를 잇지 않는다.
	ItemInstance = FPDItemInstance();
	EnsureItemInstance();
	RecordLoadedAmmo();
	ApplyStatePresentation();
	PlaceOnGround();
	ForceNetUpdate();
	return true;
}

APDWorldItemActor* APDWorldItemActor::SpawnFromInstance(
	UWorld* World,
	TSubclassOf<APDWorldItemActor> ItemClass,
	const UPDItemDefinition* Definition,
	const FPDItemInstance& Instance,
	const FTransform& Transform)
{
	if (!World || World->GetNetMode() == NM_Client || !ItemClass || !Definition ||
		!Instance.IsSet() || Instance.ItemId != Definition->ItemId)
	{
		return nullptr;
	}

	APDWorldItemActor* Item = World->SpawnActorDeferred<APDWorldItemActor>(
		ItemClass,
		Transform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!Item)
	{
		return nullptr;
	}

	// Definition 에셋은 런타임에 바꾸지 않는다. 복제 프로퍼티가 non-const 포인터라 맞춘다.
	Item->ItemDefinition = const_cast<UPDItemDefinition*>(Definition);
	Item->ItemInstance = Instance;
	Item->RuntimeState.DropLocation = Transform.GetLocation();
	Item->RuntimeState.DropRotation = Transform.Rotator();
	Item->FinishSpawning(Transform);

	// BeginPlay가 이미 돌았으면 탄창을 가득 채웠을 수 있다. 저장된 값으로 다시 맞춘다.
	if (!Item->ApplyInstance(Instance))
	{
		UE_LOG(
			LogPDWorldItem,
			Error,
			TEXT("'%s' 인스턴스로 바닥 아이템을 만들지 못했습니다."),
			*Instance.ItemId.ToString());
		Item->Destroy();
		return nullptr;
	}
	Item->PlaceOnGround();
	return Item;
}

bool APDWorldItemActor::TryStartReload_Implementation(AActor* RequestingHolder, FGameplayTag AmmoItemId)
{
	return HasAuthority() && IsValid(RequestingHolder) &&
		RuntimeState.State == EPDWorldItemState::Held &&
		RuntimeState.Holder == RequestingHolder &&
		MagazineComponent && MagazineComponent->TryStartReloadWithAmmo(AmmoItemId);
}

bool APDWorldItemActor::EnterHeldState(
	AActor* NewHolder,
	USceneComponent* AttachParent,
	FName AttachSocket)
{
	if (!HasAuthority() || !CanBePickedUp() || !IsValid(NewHolder) ||
		!IsValid(AttachParent) || AttachParent->GetOwner() != NewHolder ||
		AttachSocket.IsNone() || !AttachParent->DoesSocketExist(AttachSocket))
	{
		return false;
	}

	ItemCollision->SetSimulatePhysics(false);
	ItemCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (!AttachToComponent(
		AttachParent,
		FAttachmentTransformRules::SnapToTargetNotIncludingScale,
		AttachSocket))
	{
		ApplyStatePresentation();
		return false;
	}

	AlignGripToAttachmentSocket();
	RuntimeState.Holder = NewHolder;
	RuntimeState.State = EPDWorldItemState::Held;
	SetOwner(NewHolder);

	if (IsUsable())
	{
		UPDAbilitySystemComponent* HolderAbilitySystem =
			Cast<UPDAbilitySystemComponent>(
				UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(NewHolder));
		if (!HolderAbilitySystem ||
			!AbilitySourceComponent->GrantToAbilitySystem(HolderAbilitySystem))
		{
			UE_LOG(
				LogPDWorldItem,
				Warning,
				TEXT("Holder '%s'에 PD ASC가 없거나 Item '%s'의 Ability 부여에 실패했습니다."),
				*GetNameSafe(NewHolder),
				*GetName());
		}
	}

	ForceNetUpdate();
	BroadcastStateChanged();
	return true;
}

bool APDWorldItemActor::ExitHeldState(
	const FTransform& DropTransform,
	const FVector& /*DropImpulse*/,
	bool bLeavingWorld)
{
	if (!HasAuthority() || RuntimeState.State != EPDWorldItemState::Held)
	{
		return false;
	}

	if (!AbilitySourceComponent->Revoke(true))
	{
		UE_LOG(
			LogPDWorldItem,
			Warning,
			TEXT("Item '%s'의 Ability 회수에 실패했지만 드롭은 진행합니다."),
			*GetName());
	}

	AActor* PreviousHolder = RuntimeState.Holder;
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	SetOwner(nullptr);
	RuntimeState.Holder = nullptr;
	RuntimeState.State = EPDWorldItemState::World;
	RuntimeState.DropLocation = DropTransform.GetLocation();
	RuntimeState.DropRotation = DropTransform.Rotator();
	SetActorTransform(DropTransform, false, nullptr, ETeleportType::TeleportPhysics);
	RecordLoadedAmmo();
	ApplyStatePresentation();
	if (!bLeavingWorld)
	{
		PlaceOnGround(PreviousHolder);
	}

	// 장착 무기였으면 인벤토리에 알린다. 바닥에 놓였으면 장착칸에서 빠지고(무기는 이제
	// 바닥에 있다), 액터가 없어지는 것이면(장착칸으로 넣기 등) 장전 탄만 남긴다.
	if (UPDInventoryComponent* Inventory = EquippedInventory.Get())
	{
		SetEquippedInventory(nullptr);
		Inventory->HandleEquippedWeaponLeftHand(GetItemInstance(), !bLeavingWorld);
	}

	// 퀵슬롯 아이템이었으면 인벤토리에 알린다. 이 액터는 보여 주기용이라 바닥에 남지 않는다.
	if (UPDInventoryComponent* Inventory = QuickslotInventory.Get())
	{
		QuickslotInventory = nullptr;
		Inventory->HandleQuickslotItemLeftHand(ItemInstance.ItemId);
	}

	ForceNetUpdate();
	BroadcastStateChanged();
	return true;
}

bool APDWorldItemActor::PressUse(FGameplayAbilitySpecHandle& OutPressedHandle)
{
	return RuntimeState.State == EPDWorldItemState::Held &&
		IsUsable() &&
		AbilitySourceComponent->PressInput(OutPressedHandle);
}

bool APDWorldItemActor::ReleaseUse(FGameplayAbilitySpecHandle PressedHandle)
{
	return IsUsable() && AbilitySourceComponent->ReleaseInput(PressedHandle);
}

bool APDWorldItemActor::ActivateUseWithTarget(AActor* TargetActor)
{
	return HasAuthority() && RuntimeState.State == EPDWorldItemState::Held &&
		IsUsable() && AbilitySourceComponent->TryActivateWithTarget(TargetActor);
}

bool APDWorldItemActor::CanInteract_Implementation(
	const FPDInteractionContextStruct& Context) const
{
	const UPDHeldItemComponent* HeldItems = Context.Instigator
		? Context.Instigator->GetHeldItemComponent()
		: nullptr;
	if (!HeldItems || !CanBePickedUp() || HeldItems->AreHandsBlocked() ||
		!PDItemExchangePolicy::CanExchangeItems(Context.Instigator))
	{
		return false;
	}

	// 후보 표시와 근접 검색, 서버 확정 및 직접 상호작용 모두 같은 접근 검사를 거친다.
	const UPDInteractionComponent* Interaction = Context.Instigator->GetInteractionComponent();
	if (!Interaction || !Interaction->CanReachTarget(this))
	{
		return false;
	}

	// 손이 차 있어도 인벤토리로 주울 수 있다. 한 번에 하나만 드는 것은 손의 규칙이다.
	if (ShouldHoldOnPickUp() && HeldItems->CanPickUpItem(this))
	{
		return true;
	}
	return UPDInventoryComponent::FindForPawn(Context.Instigator) != nullptr;
}

bool APDWorldItemActor::Interact_Implementation(
	const FPDInteractionContextStruct& Context)
{
	APDCharacterBase* Picker = Context.Instigator;
	UPDHeldItemComponent* HeldItems = Picker ? Picker->GetHeldItemComponent() : nullptr;
	if (!HasAuthority() || !HeldItems || !CanInteract_Implementation(Context))
	{
		return false;
	}

	if (UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Picker))
	{
		// 바닥 물품을 주우면 진행 중인 시간 행동(재장전, 회복품 사용)을 끝내고 줍는다.
		Picker->CancelTimedActions();
		return PickUpIntoInventory(*Picker, *Inventory, *HeldItems);
	}

	// 인벤토리가 없는 몸(AI 등)은 무기만 손에 든다.
	return ShouldHoldOnPickUp() && HeldItems->CanPickUpItem(this) && HeldItems->TryPickUp(this);
}

bool APDWorldItemActor::CanBePickedUp() const
{
	// 인벤토리로 주워 파괴가 예약된 아이템은 같은 프레임의 다른 줍기에서 빠진다.
	return RuntimeState.State == EPDWorldItemState::World && bDefinitionValid &&
		!IsActorBeingDestroyed();
}

bool APDWorldItemActor::IsUsable() const
{
	return bDefinitionValid && ItemDefinition && ItemDefinition->IsUsable();
}

EPDWorldItemState APDWorldItemActor::GetItemState() const
{
	return RuntimeState.State;
}

AActor* APDWorldItemActor::GetHolder() const
{
	return RuntimeState.Holder;
}

UPDItemDefinition* APDWorldItemActor::GetItemDefinition() const
{
	return ItemDefinition;
}

void APDWorldItemActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	if (ItemDefinition)
	{
		ItemDefinition->GetOwnedGameplayTags(TagContainer);
	}
}

FPDItemInstance APDWorldItemActor::GetItemInstance() const
{
	FPDItemInstance Instance = ItemInstance;
	const UPDWeaponMagazineComponent* Magazine = GetMagazineComponent();
	if (!Magazine)
	{
		Instance.LoadedAmmo = 0;
		Instance.LoadedAmmoItemId = FGameplayTag();
	}
	else if (HasLiveMagazineState())
	{
		Instance.LoadedAmmo = Magazine->GetCurrentMagazineAmmo();
		Instance.LoadedAmmoItemId = Magazine->GetLoadedAmmoItemId();
	}
	return Instance;
}

UMeshComponent* APDWorldItemActor::GetItemMesh() const
{
	if (!ItemDefinition)
	{
		return nullptr;
	}
	return ItemDefinition->Presentation.SkeletalMesh
		? static_cast<UMeshComponent*>(SkeletalItemMesh)
		: static_cast<UMeshComponent*>(StaticItemMesh);
}

UPDAbilitySourceComponent* APDWorldItemActor::GetAbilitySourceComponent() const
{
	return AbilitySourceComponent;
}

UPDWeaponMagazineComponent* APDWorldItemActor::GetMagazineComponent() const
{
	// 탄창 Trait이 없는 아이템은 Component가 있어도 노출하지 않는다.
	return ItemDefinition && ItemDefinition->FindTrait<UPDItemMagazineTrait>()
		? MagazineComponent
		: nullptr;
}

bool APDWorldItemActor::RefreshDefinition(FString* OutError)
{
	bDefinitionValid = false;
	if (!ItemDefinition)
	{
		StaticItemMesh->SetStaticMesh(nullptr);
		SkeletalItemMesh->SetSkeletalMesh(nullptr);
		AbilitySourceComponent->ConfigureAbilityDefinition(nullptr);
		if (OutError)
		{
			*OutError = TEXT("ItemDefinition이 비어 있습니다.");
		}
		return false;
	}

	FString Error;
	if (!ItemDefinition->Validate(Error))
	{
		if (OutError)
		{
			*OutError = MoveTemp(Error);
		}
		return false;
	}

	const FPDItemPresentationStruct& Presentation = ItemDefinition->Presentation;
	StaticItemMesh->SetStaticMesh(Presentation.StaticMesh);
	SkeletalItemMesh->SetSkeletalMesh(Presentation.SkeletalMesh);
	StaticItemMesh->SetRelativeTransform(Presentation.MeshRelativeTransform);
	SkeletalItemMesh->SetRelativeTransform(Presentation.MeshRelativeTransform);
	StaticItemMesh->SetVisibility(IsValid(Presentation.StaticMesh), true);
	SkeletalItemMesh->SetVisibility(IsValid(Presentation.SkeletalMesh), true);
	ItemCollision->SetSphereRadius(Presentation.CollisionRadius);
	if (!AbilitySourceComponent->ConfigureAbilityDefinition(ItemDefinition->UseAction))
	{
		if (OutError)
		{
			*OutError = TEXT("Grant 중인 Ability Definition은 교체할 수 없습니다.");
		}
		return false;
	}

	bDefinitionValid = true;
	if (OutError)
	{
		OutError->Reset();
	}
	return true;
}

void APDWorldItemActor::EnsureItemInstance()
{
	if (!HasAuthority() || !ItemDefinition)
	{
		return;
	}

	if (!ItemInstance.IsSet() || ItemInstance.ItemId != ItemDefinition->ItemId)
	{
		ItemInstance = FPDItemInstance::MakeNew(
			ItemDefinition->ItemId,
			FMath::Clamp(InitialQuantity, 1, ItemDefinition->MaxStackSize));
	}
}

bool APDWorldItemActor::ApplyInstance(const FPDItemInstance& Instance)
{
	if (!HasAuthority() || RuntimeState.State != EPDWorldItemState::World ||
		!bDefinitionValid || !ItemDefinition || !Instance.IsSet() ||
		Instance.ItemId != ItemDefinition->ItemId ||
		Instance.Quantity > ItemDefinition->MaxStackSize ||
		!MagazineComponent ||
		!MagazineComponent->InitializeMagazineWithAmmo(Instance.LoadedAmmo, Instance.LoadedAmmoItemId))
	{
		return false;
	}

	ItemInstance = Instance;
	ForceNetUpdate();
	return true;
}

void APDWorldItemActor::RecordLoadedAmmo()
{
	if (!HasAuthority())
	{
		return;
	}

	const UPDWeaponMagazineComponent* Magazine = GetMagazineComponent();
	ItemInstance.LoadedAmmo = Magazine ? Magazine->GetCurrentMagazineAmmo() : 0;
	ItemInstance.LoadedAmmoItemId = Magazine ? Magazine->GetLoadedAmmoItemId() : FGameplayTag();
}

bool APDWorldItemActor::HasLiveMagazineState() const
{
	if (HasAuthority())
	{
		return true;
	}

	const APawn* HolderPawn = Cast<APawn>(RuntimeState.Holder);
	return RuntimeState.State == EPDWorldItemState::Held && HolderPawn &&
		HolderPawn->IsLocallyControlled();
}

bool APDWorldItemActor::ShouldHoldOnPickUp() const
{
	// 손에 드는 것은 무기와 퀵슬롯 아이템뿐이다. 퀵슬롯 아이템은 인벤토리에서
	// 꺼내 드는 것이므로(6단계) 바닥에서 바로 손에 드는 것은 무기다.
	return ItemDefinition && ItemDefinition->IsWeapon();
}

bool APDWorldItemActor::PickUpIntoInventory(
	APDCharacterBase& Picker,
	UPDInventoryComponent& Inventory,
	UPDHeldItemComponent& Hand)
{
	const FPDItemInstance Instance = GetItemInstance();
	bool bHeld = false;
	const EPDItemContainerResult Result = ShouldHoldOnPickUp()
		? Inventory.ServerPickUpWeapon(*this, Hand, bHeld)
		: Inventory.ServerAddItem(Instance);
	if (Result != EPDItemContainerResult::Success)
	{
		if (UPDInventoryCommandComponent* Commands = UPDInventoryCommandComponent::FindForPawn(&Picker))
		{
			Commands->NotifyPickupRejected(Instance.ItemId, Result);
		}
		return false;
	}

	// 손에 들지 않았으면 장착칸이나 인벤토리로 옮겨 갔으니 바닥에서 없앤다.
	if (!bHeld)
	{
		Destroy();
	}
	return true;
}

void APDWorldItemActor::SetEquippedInventory(UPDInventoryComponent* Inventory)
{
	if (!HasAuthority())
	{
		return;
	}

	EquippedInventory = Inventory;
	if (MagazineComponent)
	{
		if (Inventory)
		{
			MagazineComponent->OnMagazineChanged.AddUniqueDynamic(this, &ThisClass::HandleMagazineChanged);
		}
		else
		{
			MagazineComponent->OnMagazineChanged.RemoveDynamic(this, &ThisClass::HandleMagazineChanged);
		}
	}
}

bool APDWorldItemActor::IsEquippedBy(const UPDInventoryComponent* Inventory) const
{
	return Inventory && EquippedInventory.Get() == Inventory;
}

void APDWorldItemActor::SetQuickslotInventory(UPDInventoryComponent* Inventory)
{
	if (HasAuthority())
	{
		QuickslotInventory = Inventory;
	}
}

bool APDWorldItemActor::IsQuickslotItemOf(const UPDInventoryComponent* Inventory) const
{
	return Inventory && QuickslotInventory.Get() == Inventory;
}

void APDWorldItemActor::HandleMagazineChanged(int32 CurrentMagazineAmmo, int32 MagazineCapacity)
{
	if (UPDInventoryComponent* Inventory = EquippedInventory.Get())
	{
		Inventory->RecordEquippedAmmo(
			ItemInstance.InstanceId,
			CurrentMagazineAmmo,
			MagazineComponent ? MagazineComponent->GetLoadedAmmoItemId() : FGameplayTag());
	}
}

void APDWorldItemActor::AlignGripToAttachmentSocket()
{
	// 바닥용 회전·높이 보정을 손에 들 때는 지운다. Grip도 원래 저작한 변환으로 맞춘다.
	if (ItemDefinition)
	{
		StaticItemMesh->SetRelativeTransform(ItemDefinition->Presentation.MeshRelativeTransform);
		SkeletalItemMesh->SetRelativeTransform(ItemDefinition->Presentation.MeshRelativeTransform);
	}
	UMeshComponent* Mesh = GetItemMesh();
	const FName GripSocket = ItemDefinition
		? ItemDefinition->Presentation.GripSocketName
		: NAME_None;
	// SkeletalMesh의 DoesSocketExist는 같은 이름의 본도 허용한다. 외부 총
	// 애셋의 Grip 본을 소켓으로 오인하면 프리뷰에서 맞춘 회전을 다시 돌린다.
	// GripSocketName은 실제 소켓만 사용하고, 없으면 메시 원점으로 붙인다.
	const USkeletalMeshComponent* SkeletalMesh = Cast<USkeletalMeshComponent>(Mesh);
	const bool bHasGripSocket = Mesh && !GripSocket.IsNone() &&
		(SkeletalMesh
			? SkeletalMesh->GetSocketByName(GripSocket) != nullptr
			: Mesh->DoesSocketExist(GripSocket));
	if (!bHasGripSocket)
	{
		SetActorRelativeTransform(FTransform::Identity);
		return;
	}

	SetActorRelativeTransform(
		Mesh->GetSocketTransform(GripSocket, RTS_Actor).Inverse());
}

void APDWorldItemActor::RefreshReplicatedAttachment()
{
	if (HasAuthority())
	{
		return;
	}

	if (RuntimeState.State == EPDWorldItemState::World)
	{
		if (GetRootComponent() && GetRootComponent()->GetAttachParent())
		{
			DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		}
		SetActorLocationAndRotation(
			RuntimeState.DropLocation,
			RuntimeState.DropRotation,
			false,
			nullptr,
			ETeleportType::TeleportPhysics);
		return;
	}

	if (!IsValid(RuntimeState.Holder))
	{
		return;
	}

	UPDHeldItemComponent* HolderItems =
		RuntimeState.Holder->FindComponentByClass<UPDHeldItemComponent>();
	const FName AttachSocket = HolderItems
		? HolderItems->ResolveHolderSocketName(ItemDefinition)
		: NAME_None;
	USceneComponent* AttachParent = HolderItems
		? HolderItems->GetAttachmentComponentForItem(ItemDefinition)
		: nullptr;
	if (!AttachParent || AttachSocket.IsNone() ||
		!AttachParent->DoesSocketExist(AttachSocket))
	{
		return;
	}

	if (GetRootComponent()->GetAttachParent() != AttachParent ||
		GetAttachParentSocketName() != AttachSocket)
	{
		AttachToComponent(
			AttachParent,
			FAttachmentTransformRules::SnapToTargetNotIncludingScale,
			AttachSocket);
	}
	AlignGripToAttachmentSocket();
}

void APDWorldItemActor::ApplyStatePresentation()
{
	ItemCollision->SetSimulatePhysics(false);
	ItemCollision->SetEnableGravity(false);
	StaticItemMesh->SetSimulatePhysics(false);
	SkeletalItemMesh->SetSimulatePhysics(false);
	StaticItemMesh->SetEnableGravity(false);
	SkeletalItemMesh->SetEnableGravity(false);
	StaticItemMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkeletalItemMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	if (!bDefinitionValid || !ItemDefinition)
	{
		ItemCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return;
	}

	if (RuntimeState.State == EPDWorldItemState::Held)
	{
		ItemCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return;
	}

	// 플레이어·탄·카메라는 통과하고, 상호작용 탐색(Visibility)만 받는다.
	ItemCollision->SetCollisionObjectType(ECC_WorldDynamic);
	ItemCollision->SetCollisionResponseToAllChannels(ECR_Ignore);
	ItemCollision->SetCollisionResponseToChannel(ECC_Visibility, ECR_Overlap);
	ItemCollision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ItemCollision->SetGenerateOverlapEvents(false);

	const FPDItemPresentationStruct& Presentation = ItemDefinition->Presentation;
	FTransform WorldMeshTransform = Presentation.MeshRelativeTransform;
	WorldMeshTransform.SetRotation(
		(Presentation.WorldRotationOffset.Quaternion() * WorldMeshTransform.GetRotation()).GetNormalized());
	StaticItemMesh->SetRelativeTransform(WorldMeshTransform);
	SkeletalItemMesh->SetRelativeTransform(WorldMeshTransform);
	if (UMeshComponent* Mesh = GetItemMesh())
	{
		// 충돌 구는 지면 위에 남겨 줍기가 가능하게 하고, 보이는 메시의 아래쪽만 지면에 맞춘다.
		const FVector Up = GetActorUpVector();
		const double Bottom = PDWorldItem::GetMeshBottomOffset(*Mesh, GetActorLocation(), Up);
		Mesh->AddWorldOffset(Up * (-ItemCollision->GetScaledSphereRadius() + PDWorldItem::GroundClearance - Bottom));
	}
}

void APDWorldItemActor::PlaceOnGround(const AActor* IgnoredActor)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || !bDefinitionValid || RuntimeState.State != EPDWorldItemState::World)
	{
		return;
	}

	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDItemGround), true, this);
	Params.AddIgnoredActor(IgnoredActor);
	const FVector Origin = GetActorLocation();
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits,
		Origin + FVector::UpVector * PDWorldItem::GroundTraceUp,
		Origin - FVector::UpVector * PDWorldItem::GroundTraceDown, Objects, Params);
	for (const FHitResult& Hit : Hits)
	{
		const UPrimitiveComponent* Surface = Hit.GetComponent();
		// 다른 아이템·몸·트리거 위에는 놓지 않는다. 위를 향한 실제 지형 표면만 쓴다.
		if (!Surface || Hit.bStartPenetrating || Hit.ImpactNormal.Z < 0.25f ||
			Surface->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block ||
			Cast<APDWorldItemActor>(Hit.GetActor()) || Cast<APawn>(Hit.GetActor()))
		{
			continue;
		}
		const FQuat Rotation = FRotationMatrix::MakeFromZX(Hit.ImpactNormal, GetActorForwardVector()).ToQuat();
		SetActorLocationAndRotation(
			Hit.ImpactPoint + Hit.ImpactNormal * ItemCollision->GetScaledSphereRadius(),
			Rotation, false, nullptr, ETeleportType::TeleportPhysics);
		ApplyStatePresentation();
		break;
	}

	// 클라이언트가 자기 월드에서 다시 탐색하지 않고 서버의 확정된 배치를 그대로 받는다.
	RuntimeState.DropLocation = GetActorLocation();
	RuntimeState.DropRotation = GetActorRotation();
	ForceNetUpdate();
}

void APDWorldItemActor::OnRep_RuntimeState()
{
	RefreshReplicatedAttachment();
	ApplyStatePresentation();

	// 구조체 안의 다른 필드만 바뀌어도 RepNotify는 다시 온다. Holder는 언제나
	// State 전이와 함께 바뀌므로, 상태가 실제로 달라졌을 때만 알린다.
	const bool bStateChanged =
		!bHasObservedState || LastObservedState != RuntimeState.State;
	LastObservedState = RuntimeState.State;
	bHasObservedState = true;
	if (bStateChanged)
	{
		BroadcastStateChanged();
	}
}

void APDWorldItemActor::OnRep_ItemDefinition()
{
	RefreshDefinition();
	RefreshReplicatedAttachment();
	ApplyStatePresentation();
}

void APDWorldItemActor::BroadcastStateChanged()
{
	HandleRuntimeItemStateChanged(RuntimeState.State, RuntimeState.Holder);
	OnItemStateChanged.Broadcast(RuntimeState.State, RuntimeState.Holder);
}

void APDWorldItemActor::HandleRuntimeItemStateChanged(
	EPDWorldItemState NewState,
	AActor* NewHolder)
{
	if (HasAuthority() && NewState != EPDWorldItemState::Held &&
		MagazineComponent)
	{
		MagazineComponent->CancelReload();
	}

	// 손을 떠났거나 새로 들었으면 이전 소유자가 보내 둔 재장전 요청은 의미가 없다.
	// 남겨 두면 다시 주웠을 때 답이 오지 않는 요청 때문에 쏠 수 없다.
	if (MagazineComponent)
	{
		MagazineComponent->ClearReloadRequest();
	}
}

void APDWorldItemActor::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDWorldItemActor, ItemDefinition);
	DOREPLIFETIME(APDWorldItemActor, RuntimeState);
	DOREPLIFETIME(APDWorldItemActor, ItemInstance);
}
